package hwarangdo.manager.domain;

import java.util.*;

public record Platform(String os, String arch) {
  public Platform {
    if (!Set.of("windows", "linux", "macos").contains(os)
        || !Set.of("x86_64", "aarch64").contains(arch))
      throw new IllegalArgumentException("Unsupported platform: " + os + "-" + arch);
  }

  public String key() {
    return os + "-" + arch;
  }

  public String executable(String name) {
    return name + (os.equals("windows") ? ".exe" : "");
  }
}
