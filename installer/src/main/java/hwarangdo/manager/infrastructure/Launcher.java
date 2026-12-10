package hwarangdo.manager.infrastructure;

import java.io.*;
import java.nio.file.*;

/**
 * Install stable native entry points explicitly, without changing any system-wide configuration.
 */
public final class Launcher {
  private Launcher() {}

  public static boolean nativeImage() {
    return System.getProperty("org.graalvm.nativeimage.imagecode") != null;
  }

  public static String invokedName() {
    return ProcessHandle.current()
        .info()
        .command()
        .map(p -> Path.of(p).getFileName().toString())
        .orElse("");
  }

  public static Path invokedRoot() {
    return ProcessHandle.current()
        .info()
        .command()
        .map(Path::of)
        .map(Path::toAbsolutePath)
        .map(Path::getParent)
        .map(Path::getParent)
        .orElse(null);
  }

  public static void bootstrap(Store store, PlatformAdapter platform) throws IOException {
    if (!nativeImage())
      throw new IOException(
          "Bootstrap requires the native-image distribution; JVM users can run hrd-manager run"
              + " directly");
    Path source = Path.of(ProcessHandle.current().info().command().orElseThrow());
    Path bin = store.root.resolve("bin");
    for (String name : new String[] {"hrd-manager", "hrd"}) {
      Path target = bin.resolve(platform.platform().executable(name));
      if (Files.exists(target, LinkOption.NOFOLLOW_LINKS)) {
        if (Files.isRegularFile(target, LinkOption.NOFOLLOW_LINKS)
            && Store.sha(target).equals(Store.sha(source))) continue;
        throw new IOException("Existing launcher is not this manager; replace manually: " + target);
      }
      Path tmp = Files.createTempFile(bin, ".launcher-", ".tmp");
      try {
        Files.copy(
            source, tmp, StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.COPY_ATTRIBUTES);
        Store.move(tmp, target, false);
      } finally {
        Files.deleteIfExists(tmp);
      }
    }
  }

  public static String shellPath(Store store, PlatformAdapter adapter) {
    String p = store.root.resolve("bin").toString();
    if (adapter.platform().os().equals("windows"))
      return "Add only this directory to your user Path: " + p;
    return "export PATH='" + p.replace("'", "'\"'\"'") + "':\"$PATH\"";
  }
}
