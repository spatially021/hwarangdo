package hwarangdo.manager.infrastructure;

import static java.nio.file.LinkOption.NOFOLLOW_LINKS;

import java.io.*;
import java.nio.file.*;
import java.util.*;

/** Explicit opt-in changes only the current user's PATH; never registers LLVM. */
public final class PathRegistration {
  private PathRegistration() {}

  public static void register(Store store, PlatformAdapter platform)
      throws IOException, InterruptedException {
    Path receipt = store.root.resolve("state/path-registration.toml");
    if (Files.exists(receipt, NOFOLLOW_LINKS)) return;
    String bin = store.root.resolve("bin").toString();
    if (bin.contains("\n") || bin.contains("\r") || bin.contains(java.io.File.pathSeparator))
      throw new IOException("Installation path cannot be represented in PATH");
    if (platform.platform().os().equals("windows")) {
      // Do not record or remove an entry the user had already supplied.
      if (windows(bin, true)) Store.atomic(receipt, "schema = 1\nmethod = \"windows\"\n");
    } else {
      Path profile = profile(platform);
      Store.checkAncestors(profile.getParent());
      if (Files.exists(profile, NOFOLLOW_LINKS) && !Files.isRegularFile(profile, NOFOLLOW_LINKS))
        throw new IOException("Refusing non-regular shell profile: " + profile);
      String block = block(store, platform);
      String current = Files.exists(profile, NOFOLLOW_LINKS) ? Files.readString(profile) : "";
      if (current.contains(block)) return;
      // Append instead of overwriting user configuration; remove only this exact block later.
      Files.writeString(
          profile, block, StandardOpenOption.CREATE, StandardOpenOption.APPEND, NOFOLLOW_LINKS);
      Store.atomic(
          receipt,
          "schema = 1\nmethod = \"profile\"\nprofile = " + TomlCodec.q(profile.toString()) + "\n");
    }
  }

  public static void unregister(Store store, PlatformAdapter platform)
      throws IOException, InterruptedException {
    Path receipt = store.root.resolve("state/path-registration.toml");
    if (!Files.exists(receipt, NOFOLLOW_LINKS)) return;
    var saved = TomlCodec.read(receipt);
    String method = TomlCodec.required(saved, "method");
    String bin = store.root.resolve("bin").toString();
    if (method.equals("windows") && platform.platform().os().equals("windows")) windows(bin, false);
    else if (method.equals("profile") && !platform.platform().os().equals("windows")) {
      Path profile = profile(platform);
      if (!profile.toString().equals(TomlCodec.required(saved, "profile")))
        throw new IOException("Profile changed; remove PATH entry manually");
      if (Files.exists(profile, NOFOLLOW_LINKS)) {
        if (!Files.isRegularFile(profile, NOFOLLOW_LINKS))
          throw new IOException("Refusing non-regular shell profile");
        String current = Files.readString(profile);
        String block = block(store, platform);
        int pos = current.indexOf(block);
        if (pos >= 0) {
          if (current.indexOf(block, pos + block.length()) >= 0)
            throw new IOException("Ambiguous PATH blocks; remove manually");
          replaceProfile(
              profile, current.substring(0, pos) + current.substring(pos + block.length()));
        } else throw new IOException("Managed PATH block was edited; remove manually");
      }
    } else throw new IOException("Unknown PATH registration method");
    Files.delete(receipt);
  }

  private static void replaceProfile(Path profile, String content) throws IOException {
    Store.checkAncestors(profile.getParent());
    Path temp = Files.createTempFile(profile.getParent(), ".hrd-profile-", ".tmp");
    try {
      Files.copy(
          profile, temp, StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.COPY_ATTRIBUTES);
      Files.writeString(temp, content, StandardOpenOption.TRUNCATE_EXISTING, NOFOLLOW_LINKS);
      Store.move(temp, profile, true);
    } finally {
      Files.deleteIfExists(temp);
    }
  }

  private static Path profile(PlatformAdapter p) {
    return Path.of(
            System.getProperty("user.home"),
            p.platform().os().equals("macos") ? ".zprofile" : ".profile")
        .toAbsolutePath()
        .normalize();
  }

  private static String block(Store s, PlatformAdapter p) {
    return "\n# HwarangDo Manager PATH (managed)\n"
        + Launcher.shellPath(s, p)
        + "\n# End HwarangDo Manager PATH\n";
  }

  private static boolean windows(String bin, boolean add) throws IOException, InterruptedException {
    String system = System.getenv("SystemRoot");
    if (system == null) throw new IOException("Missing SystemRoot");
    String script =
        "\n"
            + "$ErrorActionPreference='Stop'\n"
            + "$p=[Environment]::GetEnvironmentVariable('Path','User')\n"
            + "$parts=@(); if($p){$parts=@($p -split ';')}\n"
            + "$bin=$env:HRD_PATH_ENTRY\n"
            + "$found=$parts -contains $bin\n"
            + "if($env:HRD_PATH_ACTION -eq 'add'){if(-not $found){$parts+= $bin;"
            + " [Environment]::SetEnvironmentVariable('Path',($parts -join ';'),'User');"
            + " 'changed'}else{'unchanged'}}else{if($found){$parts=@($parts | Where-Object {$_ -ne"
            + " $bin}); [Environment]::SetEnvironmentVariable('Path',($parts -join ';'),'User');"
            + " 'changed'}else{'unchanged'}}";
    ProcessBuilder pb =
        new ProcessBuilder(
                Path.of(system, "System32", "WindowsPowerShell", "v1.0", "powershell.exe")
                    .toString(),
                "-NoLogo",
                "-NoProfile",
                "-NonInteractive",
                "-Command",
                script)
            .redirectErrorStream(true);
    pb.environment().put("HRD_PATH_ENTRY", bin);
    pb.environment().put("HRD_PATH_ACTION", add ? "add" : "remove");
    Process child = pb.start();
    String result = new String(child.getInputStream().readAllBytes()).trim();
    if (child.waitFor() != 0) throw new IOException("User PATH registration failed: " + result);
    if (!Set.of("changed", "unchanged").contains(result))
      throw new IOException("Unexpected PATH registration response");
    return result.equals("changed");
  }
}
