package hwarangdo.manager;

import static org.junit.jupiter.api.Assertions.*;

import hwarangdo.manager.cli.Main;
import hwarangdo.manager.domain.*;
import hwarangdo.manager.infrastructure.*;
import java.io.*;
import java.nio.file.*;
import java.util.*;
import java.util.zip.GZIPOutputStream;
import org.apache.commons.compress.archivers.tar.*;
import org.apache.commons.compress.archivers.zip.*;
import org.junit.jupiter.api.*;
import org.junit.jupiter.api.io.TempDir;

class ManagerTest {
  @TempDir Path temp;
  PlatformAdapter platform = PlatformAdapter.detect();
  Path repo, root;

  @BeforeEach
  void setup() throws Exception {
    temp = temp.toRealPath();
    repo = Files.createDirectory(temp.resolve("repo"));
    Files.createDirectory(repo.resolve("releases"));
    root = temp.resolve("home");
    zip(
        repo.resolve("llvm.zip"),
        Map.of("bin/" + platform.platform().executable("clang++"), "fixture clang"));
    release("1.0", false);
    release("2.0", false);
    release("3.0", true);
    Files.writeString(repo.resolve("index.toml"), "schema = 1\nstable = \"2.0\"\n");
  }

  void zip(Path path, Map<String, String> files) throws Exception {
    try (var zip = new ZipArchiveOutputStream(path.toFile())) {
      for (var f : files.entrySet()) {
        var e = new ZipArchiveEntry(f.getKey());
        e.setUnixMode(0100755);
        zip.putArchiveEntry(e);
        zip.write(f.getValue().getBytes(java.nio.charset.StandardCharsets.UTF_8));
        zip.closeArchiveEntry();
      }
    }
  }

  void release(String version, boolean corrupt) throws Exception {
    Path compiler = repo.resolve("compiler-" + version + ".zip"),
        sdk = repo.resolve("sdk-" + version + ".zip");
    zip(compiler, Map.of("bin/" + platform.platform().executable("hrd"), "compiler " + version));
    String arch = platform.platform().arch();
    String target =
        switch (platform.platform().os()) {
          case "windows" -> arch + "-pc-windows-msvc";
          case "macos" -> arch + "-apple-darwin";
          default -> arch + "-unknown-linux-gnu";
        };
    String library =
        platform.platform().os().equals("windows") ? "hrd_runtime.lib" : "libhrd_runtime.a";
    String runtime = "lib/hwarangdo/targets/" + target;
    String json =
        "{\"sdkVersion\":\""
            + version
            + "\",\"compilerVersion\":\""
            + version
            + "\",\"llvmVersion\":\"21.1.8\",\"target\":\""
            + target
            + "\",\"runtimeLibrary\":\""
            + library
            + "\",\"paths\":{\"runtime\":\""
            + runtime
            + "\",\"include\":\"include/hwarangdo\"}}";
    zip(
        sdk,
        Map.of(
            "share/hwarangdo/sdk.json",
            json,
            runtime + "/" + library,
            "runtime " + version,
            "include/hwarangdo/hrd_runtime.h",
            "header"));
    StringBuilder b = new StringBuilder("schema = 1\nversion = " + TomlCodec.q(version) + "\n");
    for (var type : PackageId.Type.values()) {
      String name = type.name().toLowerCase(Locale.ROOT);
      Path file =
          switch (type) {
            case COMPILER -> compiler;
            case SDK -> sdk;
            case LLVM -> repo.resolve("llvm.zip");
          };
      b.append("[artifacts.")
          .append(platform.platform().key())
          .append('.')
          .append(name)
          .append("]\nversion = ")
          .append(TomlCodec.q(type == PackageId.Type.LLVM ? "21.1.8" : version))
          .append("\nurl = ")
          .append(TomlCodec.q("../" + file.getFileName()))
          .append("\nsha256 = ")
          .append(
              TomlCodec.q(corrupt && type == PackageId.Type.SDK ? "0".repeat(64) : Store.sha(file)))
          .append("\nformat = \"zip\"\n");
    }
    Files.writeString(repo.resolve("releases/" + version + ".toml"), b.toString());
  }

  int cli(String... args) throws Exception {
    var a =
        new ArrayList<>(
            List.of("--root", root.toString(), "--repository", repo.toUri().toString()));
    a.addAll(List.of(args));
    return Main.execute(a, new PrintStream(OutputStream.nullOutputStream()));
  }

  InstallationState state() throws Exception {
    return TomlCodec.load(new Store(root), platform.platform());
  }

  @Test
  void fullLifecycleAndSharedLlvm() throws Exception {
    assertEquals(0, cli("install", "1.0"));
    var one = state();
    String llvm = one.releases().get("1.0").packages().get(PackageId.Type.LLVM).location();
    assertEquals("1.0", one.active());
    assertEquals(0, cli("update"));
    var two = state();
    assertEquals("2.0", two.active());
    assertEquals(2, two.releases().size());
    assertEquals(llvm, two.releases().get("2.0").packages().get(PackageId.Type.LLVM).location());
    assertEquals(0, cli("use", "1.0"));
    assertEquals("1.0", state().active());
    Path damaged =
        new Store(root)
            .object(state().releases().get("1.0").prefix())
            .resolve("bin")
            .resolve(platform.platform().executable("hrd"));
    Files.writeString(damaged, "tampered");
    assertEquals(1, cli("doctor"));
    assertEquals(0, cli("repair"));
    assertEquals(0, cli("doctor"));
    Path outside = Files.writeString(temp.resolve("outside.txt"), "keep");
    Path unknown =
        Files.createDirectory(root.resolve("objects").resolve(UUID.randomUUID().toString()));
    Files.writeString(unknown.resolve("keep"), "keep");
    assertEquals(0, cli("uninstall", "1.0"));
    assertTrue(Files.exists(new Store(root).object(llvm)));
    assertEquals(0, cli("uninstall"));
    assertFalse(Files.exists(new Store(root).object(llvm)));
    assertEquals("keep", Files.readString(outside));
    assertTrue(Files.exists(unknown.resolve("keep")));
    assertTrue(state().releases().isEmpty());
  }

  @Test
  void failedUpdateRetainsStateAndFiles() throws Exception {
    cli("install", "1.0");
    var before = state();
    assertThrows(IOException.class, () -> cli("update", "3.0"));
    assertEquals(before, state());
    assertEquals(0, cli("doctor"));
    assertFalse(Files.exists(new Store(root).journal));
  }

  @Test
  void damagedSharedPackageRepairedForAllVersions() throws Exception {
    cli("install", "1.0");
    cli("update");
    var s = state();
    var id = s.releases().get("1.0").packages().get(PackageId.Type.LLVM).location();
    Files.delete(
        new Store(root)
            .object(id)
            .resolve("bin")
            .resolve(platform.platform().executable("clang++")));
    assertEquals(1, cli("doctor"));
    cli("repair");
    var updated = state();
    var fresh = updated.releases().get("1.0").packages().get(PackageId.Type.LLVM).location();
    assertNotEquals(id, fresh);
    assertEquals(
        fresh, updated.releases().get("2.0").packages().get(PackageId.Type.LLVM).location());
    assertEquals(0, cli("doctor"));
  }

  @Test
  void zipTraversalAndSymlinkRejected() throws Exception {
    Path zip = temp.resolve("escape.zip");
    zip(zip, Map.of("../escaped", "bad"));
    Path dest = Files.createDirectory(temp.resolve("dest"));
    assertThrows(IOException.class, () -> Artifacts.extract(zip, dest, "zip"));
    assertFalse(Files.exists(temp.resolve("escaped")));
    Path symlink = temp.resolve("symlink.zip");
    try (var z = new ZipArchiveOutputStream(symlink.toFile())) {
      var entry = new ZipArchiveEntry("link");
      entry.setUnixMode(0120777);
      z.putArchiveEntry(entry);
      z.write("../outside".getBytes());
      z.closeArchiveEntry();
    }
    assertThrows(IOException.class, () -> Artifacts.extract(symlink, dest, "zip"));
  }

  @Test
  void tarHardLinkRejected() throws Exception {
    Path tar = temp.resolve("bad.tar.gz");
    try (var t = new TarArchiveOutputStream(new GZIPOutputStream(Files.newOutputStream(tar)))) {
      var e = new TarArchiveEntry("link", TarConstants.LF_LINK);
      e.setLinkName("../outside");
      t.putArchiveEntry(e);
      t.closeArchiveEntry();
    }
    Path dest = Files.createDirectory(temp.resolve("tar-dest"));
    assertThrows(IOException.class, () -> Artifacts.extract(tar, dest, "tar.gz"));
  }

  @Test
  void interruptedJournalRetainsLiveObjectsAndCleansOnlyRecordedIds() throws Exception {
    cli("install", "1.0");
    var s = state();
    Store store = new Store(root);
    String abandoned = UUID.randomUUID().toString();
    Files.createDirectory(store.object(abandoned));
    Files.writeString(store.object(abandoned).resolve("x"), "abandoned");
    Store.atomic(
        store.journal,
        "schema = 1\ntarget = "
            + TomlCodec.q(UUID.randomUUID().toString())
            + "\ncreated = "
            + TomlCodec.ids(List.of(abandoned))
            + "\nprevious = "
            + TomlCodec.ids(s.locations())
            + "\n");
    cli("clean");
    assertFalse(Files.exists(store.object(abandoned)));
    assertEquals(s, state());
    assertEquals(0, cli("doctor"));
  }

  @Test
  void rejectsUnownedRootAndInvalidVersion() throws Exception {
    Files.createDirectory(root);
    Files.writeString(root.resolve("user.txt"), "keep");
    assertThrows(IOException.class, () -> new Store(root));
    assertThrows(IllegalArgumentException.class, () -> PackageId.validateVersion("../outside"));
  }

  @Test
  void noExternalLlvmPathRegistrationAndProcessLocalToolchain() throws Exception {
    cli("install", "1.0");
    Store store = new Store(root);
    var r = state().releases().get("1.0");
    Path llvm = store.object(r.packages().get(PackageId.Type.LLVM).location());
    var pb = platform.compiler(store.object(r.prefix()), llvm, List.of("build", "with spaces"));
    assertEquals("with spaces", pb.command().getLast());
    assertTrue(
        pb.environment()
            .get("PATH")
            .startsWith(llvm.resolve("bin").toString() + File.pathSeparator));
    assertEquals(
        llvm.resolve("bin").resolve(platform.platform().executable("clang++")).toAbsolutePath().toString(),
        pb.environment().get("HRD_CLANGXX"));
    String original = System.getProperty("user.home");
    Path fakeHome = Files.createDirectory(temp.resolve("fake-user"));
    Path profile = Files.writeString(fakeHome.resolve(".profile"), "# user settings\n");
    try {
      System.setProperty("user.home", fakeHome.toString());
      var linux = new PlatformAdapter.Linux("x86_64");
      PathRegistration.register(store, linux);
      PathRegistration.register(store, linux);
      String text = Files.readString(profile);
      assertTrue(text.contains(store.root.resolve("bin").toString()));
      assertFalse(text.contains(llvm.toString()));
      PathRegistration.unregister(store, linux);
      assertEquals("# user settings\n", Files.readString(profile));
    } finally {
      System.setProperty("user.home", original);
    }
  }

  @Test
  void staleCommittedJournalCleansUnreferencedObjects() throws Exception {
    cli("install", "1.0");
    Store store = new Store(root);
    var s = state();
    String old = UUID.randomUUID().toString();
    Files.createDirectory(store.object(old));
    Files.writeString(store.object(old).resolve("old"), "old");
    Store.atomic(
        store.journal,
        "schema = 1\ntarget = "
            + TomlCodec.q(s.generation())
            + "\ncreated = "
            + TomlCodec.ids(s.locations())
            + "\nprevious = "
            + TomlCodec.ids(List.of(old))
            + "\n");
    cli("clean");
    assertFalse(Files.exists(store.object(old)));
    assertEquals(s, state());
  }

  @Test
  void lockCannotBeAcquiredConcurrently() throws Exception {
    Store store = new Store(root);
    try (var lock = store.lock()) {
      assertThrows(java.nio.channels.OverlappingFileLockException.class, store::lock);
    }
    try (var lock = store.lock()) {
      assertTrue(lock.lock().isValid());
    }
  }

  @Test
  void launcherPropagatesCompilerExitCode() throws Exception {
    Path prefix = Files.createDirectories(temp.resolve("launch-prefix/bin")).getParent();
    Path llvm = Files.createDirectories(temp.resolve("launch-llvm/bin")).getParent();
    Path hrd = prefix.resolve("bin").resolve(platform.platform().executable("hrd"));
    Path clang = llvm.resolve("bin").resolve(platform.platform().executable("clang++"));
    Files.writeString(clang, "fixture");
    List<String> args;
    if (platform.platform().os().equals("windows")) {
      Files.copy(Path.of(System.getenv("SystemRoot"), "System32", "cmd.exe"), hrd);
      args = List.of("/d", "/c", "exit", "37");
    } else {
      Files.writeString(hrd, "#!/bin/sh\nexit 37\n");
      assertTrue(clang.toFile().setExecutable(true, true));
      assertTrue(hrd.toFile().setExecutable(true, true));
      args = List.of();
    }
    assertEquals(37, platform.compiler(prefix, llvm, args).start().waitFor());
  }

  @Test
  void cleanupDoesNotFollowSymbolicLinks() throws Exception {
    cli("install", "1.0");
    Store store = new Store(root);
    String id = state().releases().get("1.0").prefix();
    Path outside = Files.createDirectory(temp.resolve("protected"));
    Path keep = Files.writeString(outside.resolve("keep"), "keep");
    try {
      Files.createSymbolicLink(store.object(id).resolve("link"), outside);
    } catch (IOException | UnsupportedOperationException | SecurityException e) {
      Assumptions.assumeTrue(false, "Creating OS symlink requires privileges");
    }
    cli("uninstall");
    assertTrue(Files.exists(keep));
    assertEquals("keep", Files.readString(keep));
  }

  @Test
  void validTarPackageExtractsAndPreservesExecutableMode() throws Exception {
    Path tar = temp.resolve("good.tar.gz");
    byte[] content = "valid payload".getBytes(java.nio.charset.StandardCharsets.UTF_8);
    try (var t = new TarArchiveOutputStream(new GZIPOutputStream(Files.newOutputStream(tar)))) {
      var e = new TarArchiveEntry("bin/tool");
      e.setMode(0755);
      e.setSize(content.length);
      t.putArchiveEntry(e);
      t.write(content);
      t.closeArchiveEntry();
    }
    Path dest = Files.createDirectory(temp.resolve("tar-valid"));
    Artifacts.extract(tar, dest, "tar.gz");
    Path result = dest.resolve("bin/tool");
    assertArrayEquals(content, Files.readAllBytes(result));
    if (!platform.platform().os().equals("windows")) assertTrue(Files.isExecutable(result));
  }

  @Test
  void conflictingExactPackagePinIsRejectedWithoutStateChange() throws Exception {
    cli("install", "1.0");
    var before = state();
    var p = repo.resolve("releases/2.0.toml");
    String original = Files.readString(p);
    int i = original.lastIndexOf("sha256 = ");
    String changed =
        original.substring(0, i)
            + original.substring(i).replaceFirst("[0-9a-f]{64}", "0".repeat(64));
    Files.writeString(p, changed);
    assertThrows(IllegalArgumentException.class, () -> cli("update", "2.0"));
    assertEquals(before, state());
  }
}
