package hwarangdo.manager.application;

import static java.nio.file.LinkOption.NOFOLLOW_LINKS;

import hwarangdo.manager.domain.*;
import hwarangdo.manager.domain.InstallationState.*;
import hwarangdo.manager.infrastructure.*;
import java.io.*;
import java.nio.file.*;
import java.util.*;

/**
 * Serializes all state transitions; new immutable objects are published before the single atomic
 * state commit.
 */
public final class Manager {
  private final Store store;
  private final PlatformAdapter adapter;
  private final Artifacts artifacts;

  public Manager(Store store, PlatformAdapter adapter, Artifacts artifacts) {
    this.store = store;
    this.adapter = adapter;
    this.artifacts = artifacts;
  }

  public InstallationState load() throws IOException {
    return TomlCodec.load(store, adapter.platform());
  }

  private void save(InstallationState s) throws IOException {
    Store.atomic(store.state, TomlCodec.encode(s, adapter.platform()));
  }

  public void recover() throws IOException {
    if (!Files.exists(store.journal, NOFOLLOW_LINKS)) return;
    var j = TomlCodec.read(store.journal);
    var current = load();
    String target = TomlCodec.required(j, "target");
    InstallationState.validateLocation(target);
    Set<String> remove = TomlCodec.ids(j, "created");
    if (current.generation().equals(target)) remove.addAll(TomlCodec.ids(j, "previous"));
    remove.removeAll(current.locations());
    Set<String> garbage = garbage();
    garbage.addAll(remove);
    writeGarbage(garbage);
    Files.delete(store.journal);
  }

  private Set<String> garbage() throws IOException {
    return Files.exists(store.garbage, NOFOLLOW_LINKS)
        ? TomlCodec.ids(TomlCodec.read(store.garbage), "objects")
        : new HashSet<>();
  }

  private void writeGarbage(Set<String> ids) throws IOException {
    Store.atomic(store.garbage, "schema = 1\nobjects = " + TomlCodec.ids(ids) + "\n");
  }

  public void clean() throws IOException {
    var live = load().locations();
    var garbage = garbage();
    garbage.removeAll(live);
    for (String id : new HashSet<>(garbage)) {
      store.deleteId(id);
      garbage.remove(id);
      writeGarbage(garbage);
    }
  }

  private final class Transaction {
    final String id = UUID.randomUUID().toString();
    final Set<String> created = new HashSet<>();
    final InstallationState before;

    Transaction(InstallationState before) throws IOException {
      this.before = before;
      record();
    }

    void record() throws IOException {
      Store.atomic(
          store.journal,
          "schema = 1\ntarget = "
              + TomlCodec.q(id)
              + "\ncreated = "
              + TomlCodec.ids(created)
              + "\nprevious = "
              + TomlCodec.ids(before.locations())
              + "\n");
    }

    String alloc() throws IOException {
      String id = UUID.randomUUID().toString();
      if (Files.exists(store.object(id), NOFOLLOW_LINKS)
          || Files.exists(store.stage(id), NOFOLLOW_LINKS))
        throw new IOException("Object collision");
      created.add(id);
      record();
      return id;
    }

    void publish(String id, Path data) throws IOException {
      Store.move(data, store.object(id), false);
    }
  }

  public void select(String version) throws IOException {
    var before = load();
    var r = before.releases().get(version);
    if (r == null) throw new IOException("Not installed: " + version);
    if (!doctor(new InstallationState(before.generation(), version, Map.of(version, r))).isEmpty())
      throw new IOException("Selected release is damaged; repair first");
    save(new InstallationState(UUID.randomUUID().toString(), version, before.releases()));
  }

  public void remove(String version) throws IOException {
    var before = load();
    var releases = new TreeMap<>(before.releases());
    String active = before.active();
    if (version == null) {
      releases.clear();
      active = "";
    } else {
      if (releases.remove(version) == null) throw new IOException("Not installed: " + version);
      if (active.equals(version)) active = "";
    }
    Transaction tx = new Transaction(before);
    save(new InstallationState(tx.id, active, releases));
    recover();
    clean();
  }

  public void apply(DesiredState desired, boolean repair) throws IOException, InterruptedException {
    var before = load(); // caller must hold lock and recover first
    var plan = new InstallationPlanner().plan(desired, before, repair);
    Map<PackageId, InstalledPackage> available = new HashMap<>();
    for (var r : before.releases().values())
      for (var p : r.packages().values()) {
        if (packageHealthy(p)) available.put(p.manifest().id(), p);
      }
    Transaction tx = new Transaction(before);
    try {
      Map<String, InstalledRelease> result = new TreeMap<>();
      for (var entry : new TreeMap<>(desired.releases()).entrySet()) {
        String version = entry.getKey();
        var manifest = entry.getValue();
        if (!version.equals(manifest.version())) throw new IOException("Release key mismatch");
        var existing = before.releases().get(version);
        if (!plan.rebuild().contains(version)) {
          result.put(version, existing);
          continue;
        }
        Map<PackageId.Type, InstalledPackage> packages = new EnumMap<>(PackageId.Type.class);
        for (var p : manifest.packages().values()) {
          InstalledPackage installed = available.get(p.id());
          if (installed == null) {
            String id = tx.alloc();
            Path stage = store.stage(id);
            artifacts.install(p, stage);
            Path data = stage.resolve("data");
            var files = Store.inventory(data);
            if (p.id().type() == PackageId.Type.COMPILER
                && !executable(data.resolve("bin").resolve(adapter.platform().executable("hrd"))))
              throw new IOException("Compiler package lacks executable bin/hrd");
            if (p.id().type() == PackageId.Type.LLVM
                && !executable(
                    data.resolve("bin").resolve(adapter.platform().executable("clang++"))))
              throw new IOException("LLVM package lacks executable bin/clang++");
            tx.publish(id, data);
            Files.delete(stage);
            installed = new InstalledPackage(p, id, files);
            available.put(p.id(), installed);
          }
          packages.put(p.id().type(), installed);
        }
        if (existing != null && existing.packages().equals(packages) && prefixHealthy(existing)) {
          result.put(version, existing);
          continue;
        }
        String id = tx.alloc();
        Path stage = store.stage(id);
        Files.createDirectory(stage);
        Store.copyTree(store.object(packages.get(PackageId.Type.COMPILER).location()), stage);
        Store.copyTree(store.object(packages.get(PackageId.Type.SDK).location()), stage);
        validateLayout(stage, store.object(packages.get(PackageId.Type.LLVM).location()), manifest);
        var files = Store.inventory(stage);
        tx.publish(id, stage);
        result.put(version, new InstalledRelease(id, packages, files));
      }
      save(new InstallationState(tx.id, desired.active(), result));
    } catch (IOException | InterruptedException | RuntimeException e) {
      try {
        recover();
        clean();
      } catch (IOException cleanup) {
        e.addSuppressed(cleanup);
      }
      throw e;
    }
    recover(); // journal remains recoverable if state commit or cleanup is interrupted
  }

  private void validateLayout(Path prefix, Path llvm, ReleaseManifest release) throws IOException {
    Path hrd = prefix.resolve("bin").resolve(adapter.platform().executable("hrd"));
    Path clang = llvm.resolve("bin").resolve(adapter.platform().executable("clang++"));
    if (!Files.isRegularFile(hrd, NOFOLLOW_LINKS)
        || !Files.isRegularFile(clang, NOFOLLOW_LINKS)
        || !Files.isRegularFile(prefix.resolve("share/hwarangdo/sdk.json"), NOFOLLOW_LINKS))
      throw new IOException("Release lacks bin/hrd, bin/clang++ or share/hwarangdo/sdk.json");
    try (var reader = Files.newBufferedReader(prefix.resolve("share/hwarangdo/sdk.json"))) {
      var sdk = com.google.gson.JsonParser.parseReader(reader).getAsJsonObject();
      var paths = sdk.getAsJsonObject("paths");
      String runtime = paths.get("runtime").getAsString();
      String include = paths.get("include").getAsString();
      String library = sdk.get("runtimeLibrary").getAsString();
      if (library.contains("/") || library.contains("\\"))
        throw new IOException("SDK runtimeLibrary must be a filename");
      Path runtimeFile = Store.safeRelative(prefix, runtime + "/" + library);
      Path includeDir = Store.safeRelative(prefix, include);
      if (!Files.isRegularFile(runtimeFile, NOFOLLOW_LINKS)
          || !Files.isRegularFile(includeDir.resolve("hrd_runtime.h"), NOFOLLOW_LINKS))
        throw new IOException("SDK runtime or ABI header missing");
      String arch = adapter.platform().arch(), target = sdk.get("target").getAsString();
      boolean targetValid =
          switch (adapter.platform().os()) {
            case "windows" ->
                target.equals(arch + "-pc-windows-msvc") || target.equals(arch + "-pc-windows-gnu");
            case "macos" -> target.equals(arch + "-apple-darwin");
            default -> target.equals(arch + "-unknown-linux-gnu");
          };
      if (!targetValid
          || !sdk.get("llvmVersion")
              .getAsString()
              .equals(release.packages().get(PackageId.Type.LLVM).id().version())
          || !sdk.get("compilerVersion")
              .getAsString()
              .equals(release.packages().get(PackageId.Type.COMPILER).id().version())
          || !sdk.get("sdkVersion")
              .getAsString()
              .equals(release.packages().get(PackageId.Type.SDK).id().version()))
        throw new IOException("SDK manifest does not match platform and release pins");
    } catch (RuntimeException e) {
      throw new IOException("Invalid SDK JSON", e);
    }
    if (!adapter.platform().os().equals("windows")) {
      if (!hrd.toFile().setExecutable(true, true) || !Files.isExecutable(clang))
        throw new IOException("Executable permissions missing");
    }
  }

  private boolean executable(Path path) {
    return Files.isRegularFile(path, NOFOLLOW_LINKS)
        && (adapter.platform().os().equals("windows") || Files.isExecutable(path));
  }

  private boolean packageHealthy(InstalledPackage p) {
    Path base = store.object(p.location());
    if (!Store.valid(base, p.files())) return false;
    return switch (p.manifest().id().type()) {
      case LLVM ->
          executable(base.resolve("bin").resolve(adapter.platform().executable("clang++")));
      case COMPILER ->
          executable(base.resolve("bin").resolve(adapter.platform().executable("hrd")));
      case SDK -> true;
    };
  }

  private boolean prefixHealthy(InstalledRelease r) {
    Path base = store.object(r.prefix());
    return Store.valid(base, r.files())
        && executable(base.resolve("bin").resolve(adapter.platform().executable("hrd")));
  }

  public List<String> doctor(InstallationState state) {
    List<String> problems = new ArrayList<>();
    for (var e : state.releases().entrySet()) {
      var r = e.getValue();
      if (!prefixHealthy(r)) problems.add(e.getKey() + ": damaged execution prefix");
      for (var p : r.packages().values())
        if (!packageHealthy(p)) problems.add(e.getKey() + ": damaged " + p.manifest().id().key());
    }
    return problems;
  }

  public int run(InstallationState state, List<String> args)
      throws IOException, InterruptedException {
    if (state.active().isEmpty()) throw new IOException("No active release");
    var r = state.releases().get(state.active());
    if (!prefixHealthy(r) || !packageHealthy(r.packages().get(PackageId.Type.LLVM)))
      throw new IOException("Active release damaged; run repair");
    return adapter
        .compiler(
            store.object(r.prefix()),
            store.object(r.packages().get(PackageId.Type.LLVM).location()),
            args)
        .start()
        .waitFor();
  }
}
