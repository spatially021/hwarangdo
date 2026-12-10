package hwarangdo.manager.cli;

import hwarangdo.manager.application.Manager;
import hwarangdo.manager.domain.*;
import hwarangdo.manager.infrastructure.*;
import java.io.*;
import java.net.URI;
import java.nio.file.*;
import java.util.*;

public final class Main {
  public static void main(String[] args) {
    try {
      if (Launcher.nativeImage()
          && org.graalvm.nativeimage.Platform.includedIn(
              org.graalvm.nativeimage.Platform.WINDOWS.class)) {
        args = WindowsCommandLine.read();
      }
      List<String> input = new ArrayList<>(List.of(args));
      if (Launcher.nativeImage() && Set.of("hrd", "hrd.exe").contains(Launcher.invokedName())) {
        input.add(0, "run");
        input.add(0, Launcher.invokedRoot().toString());
        input.add(0, "--root");
      } else if (Launcher.nativeImage()
          && Launcher.invokedRoot() != null
          && Files.exists(Launcher.invokedRoot().resolve(".hrd-manager-v1"))) {
        input.add(0, Launcher.invokedRoot().toString());
        input.add(0, "--root");
      }
      System.exit(execute(input, System.out));
    } catch (Exception e) {
      System.err.println("hrd-manager: " + e.getMessage());
      if (e instanceof InterruptedException) Thread.currentThread().interrupt();
      System.exit(1);
    }
  }

  public static int execute(List<String> argv, PrintStream out) throws Exception {
    ArrayList<String> args = new ArrayList<>(argv);
    PlatformAdapter adapter = PlatformAdapter.detect();
    Path root = adapter.defaultRoot();
    String repo = System.getenv("HRD_RELEASE_REPOSITORY");
    if (repo == null || repo.isBlank()) repo = ReleaseRepository.DEFAULT_BASE.toString();
    String override = System.getenv("HRD_MANAGER_HOME");
    if (override != null) root = Path.of(override);
    while (!args.isEmpty() && args.get(0).startsWith("--")) {
      String key = args.remove(0);
      if (key.equals("--help")) {
        help(out);
        return 0;
      }
      if (args.isEmpty()) throw new IllegalArgumentException("Missing value for " + key);
      String value = args.remove(0);
      switch (key) {
        case "--root" -> root = Path.of(value);
        case "--repository" -> repo = value;
        default -> throw new IllegalArgumentException("Unknown option: " + key);
      }
    }
    if (args.isEmpty() || args.get(0).equals("help")) {
      help(out);
      return 0;
    }
    String command = args.remove(0);
    if (command.equals("self-update")) {
      out.println(
          "Self-update is deliberately unsupported; replace the manager distribution manually when"
              + " not running.");
      return 2;
    }
    if (!Set.of(
            "install",
            "update",
            "repair",
            "uninstall",
            "status",
            "doctor",
            "list",
            "use",
            "clean",
            "run",
            "path",
            "bootstrap",
            "register-path",
            "unregister-path")
        .contains(command)) throw new IllegalArgumentException("Unknown command: " + command);
    if (!command.equals("run")
        && (args.size() > 1
            || (!Set.of("install", "update", "uninstall", "use").contains(command)
                && !args.isEmpty()))) throw new IllegalArgumentException("Unexpected arguments");
    Store store = new Store(root);
    Artifacts artifacts = new Artifacts();
    Manager manager = new Manager(store, adapter, artifacts);
    try (var lock = store.lock()) {
      manager.recover();
      var current = manager.load();
      var desired = DesiredState.from(current);
      Map<String, ReleaseManifest> versions = new TreeMap<>(desired.releases());
      String active = desired.active();
      switch (command) {
        case "install", "update" -> {
          var repository = new ReleaseRepository(URI.create(repo), adapter.platform(), artifacts);
          String v = args.isEmpty() ? repository.latest() : args.get(0);
          var release = repository.release(v);
          var old = versions.putIfAbsent(v, release);
          if (old != null && !old.equals(release))
            throw new IOException("Installed release pin differs from repository");
          if (Launcher.nativeImage()) Launcher.bootstrap(store, adapter);
          if (old != null) manager.select(v);
          else manager.apply(new DesiredState(v, versions), false);
          out.println("Active: " + v);
        }
        case "repair" -> {
          manager.apply(desired, true);
          out.println("Repair complete");
        }
        case "uninstall" -> {
          if (args.isEmpty()) {
            versions.clear();
            active = "";
          } else {
            String v = args.get(0);
            if (versions.remove(v) == null)
              throw new IllegalArgumentException("Not installed: " + v);
            if (active.equals(v)) active = "";
          }
          manager.remove(args.isEmpty() ? null : args.get(0));
          if (args.isEmpty()) PathRegistration.unregister(store, adapter);
          out.println("Uninstall complete");
        }
        case "use" -> {
          if (args.size() != 1 || !versions.containsKey(args.get(0)))
            throw new IllegalArgumentException("Specify an installed version");
          manager.select(args.get(0));
          out.println("Active: " + args.get(0));
        }
        case "status", "list" -> {
          out.println("Root: " + store.root);
          out.println("Platform: " + adapter.platform().key());
          out.println("Active: " + (active.isEmpty() ? "(none)" : active));
          for (var e : current.releases().entrySet()) {
            out.println(
                (e.getKey().equals(active) ? "* " : "  ")
                    + e.getKey()
                    + " LLVM="
                    + e.getValue().packages().get(PackageId.Type.LLVM).manifest().id().version());
          }
        }
        case "doctor" -> {
          for (String warning : adapter.prerequisites()) out.println("NOTE: " + warning);
          var errors = manager.doctor(current);
          errors.forEach(out::println);
          out.println(errors.isEmpty() ? "Package integrity OK" : "Package integrity FAILED");
          return errors.isEmpty() ? 0 : 1;
        }
        case "clean" -> {
          manager.clean();
          out.println("Unused managed objects cleaned");
        }
        case "run" -> {
          return manager.run(current, args);
        }
        case "bootstrap" -> {
          Launcher.bootstrap(store, adapter);
          out.println(Launcher.shellPath(store, adapter));
        }
        case "register-path" -> {
          PathRegistration.register(store, adapter);
          out.println("User PATH updated; open a new login shell.");
        }
        case "unregister-path" -> {
          PathRegistration.unregister(store, adapter);
          out.println("Managed PATH entry removed.");
        }
        case "path" -> {
          out.println(Launcher.shellPath(store, adapter));
        }
      }
    }
    return 0;
  }

  private static void help(PrintStream out) {
    out.println(
        "hrd-manager [--root DIR] [--repository URI/] install|update [VERSION]\n"
            + "  repair | uninstall [VERSION] | status | doctor | list | use VERSION | clean |"
            + " bootstrap | path | register-path | unregister-path\n"
            + "  run [HRD arguments] | self-update (unsupported)\n"
            + "Default release repository: " + ReleaseRepository.DEFAULT_BASE);
  }
}
