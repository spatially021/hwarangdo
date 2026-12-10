package hwarangdo.manager.infrastructure;

import hwarangdo.manager.domain.*;
import java.io.*;
import java.nio.file.*;
import java.util.*;

public interface PlatformAdapter {
  Platform platform();

  Path defaultRoot();

  default List<String> prerequisites() {
    return List.of(
        switch (platform().os()) {
          case "windows" ->
              "Compiler release requires matching Windows CRT/SDK and ABI; work SDKLocator has no"
                  + " Windows implementation.";
          case "macos" ->
              "Compiler release requires macOS SDK/system libraries; work SDKLocator has no macOS"
                  + " implementation.";
          default ->
              "Compiler release requires compatible libc, C++ runtime and system linker/headers.";
        });
  }

  default ProcessBuilder compiler(Path prefix, Path llvm, List<String> args) throws IOException {
    Path executable = prefix.resolve("bin").resolve(platform().executable("hrd"));
    Path clang = llvm.resolve("bin").resolve(platform().executable("clang++"));
    if (!Files.isRegularFile(executable, LinkOption.NOFOLLOW_LINKS)
        || !Files.isRegularFile(clang, LinkOption.NOFOLLOW_LINKS)
        || (!platform().os().equals("windows")
            && (!Files.isExecutable(executable) || !Files.isExecutable(clang))))
      throw new IOException("Missing or non-executable compiler or managed clang++");
    ArrayList<String> cmd = new ArrayList<>();
    cmd.add(executable.toString());
    cmd.addAll(args);
    ProcessBuilder pb = new ProcessBuilder(cmd).inheritIO();
    Map<String, String> env = pb.environment();
    String path = env.getOrDefault("PATH", "");
    env.put("PATH", llvm.resolve("bin") + File.pathSeparator + path);
    if (platform().os().equals("linux"))
      env.put("LD_LIBRARY_PATH", llvm.resolve("lib") + File.pathSeparator + prefix.resolve("lib"));
    if (platform().os().equals("macos"))
      env.put(
          "DYLD_LIBRARY_PATH", llvm.resolve("lib") + File.pathSeparator + prefix.resolve("lib"));
    return pb;
  }

  static PlatformAdapter detect() {
    String os = System.getProperty("os.name").toLowerCase(Locale.ROOT);
    String a = System.getProperty("os.arch").toLowerCase(Locale.ROOT);
    String arch =
        switch (a) {
          case "amd64", "x86_64" -> "x86_64";
          case "arm64", "aarch64" -> "aarch64";
          default -> throw new IllegalArgumentException("Unsupported architecture: " + a);
        };
    return os.startsWith("windows")
        ? new Windows(arch)
        : os.startsWith("mac")
            ? new MacOS(arch)
            : os.startsWith("linux") ? new Linux(arch) : unsupported(os);
  }

  private static PlatformAdapter unsupported(String os) {
    throw new IllegalArgumentException("Unsupported OS: " + os);
  }

  record Windows(String arch) implements PlatformAdapter {
    public Platform platform() {
      return new Platform("windows", arch);
    }

    public Path defaultRoot() {
      String local = System.getenv("LOCALAPPDATA");
      return local == null
          ? Path.of(System.getProperty("user.home"), "AppData", "Local", "HwarangDo")
          : Path.of(local, "HwarangDo");
    }
  }

  record Linux(String arch) implements PlatformAdapter {
    public Platform platform() {
      return new Platform("linux", arch);
    }

    public Path defaultRoot() {
      return Path.of(System.getProperty("user.home"), ".local", "share", "hwarangdo");
    }
  }

  record MacOS(String arch) implements PlatformAdapter {
    public Platform platform() {
      return new Platform("macos", arch);
    }

    public Path defaultRoot() {
      return Path.of(
          System.getProperty("user.home"), "Library", "Application Support", "HwarangDo");
    }
  }
}
