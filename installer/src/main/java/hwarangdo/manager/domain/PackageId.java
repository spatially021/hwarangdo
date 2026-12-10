package hwarangdo.manager.domain;

import java.util.Objects;

public record PackageId(Type type, String version, Platform platform) {
  public enum Type {
    COMPILER,
    SDK,
    LLVM
  }

  public PackageId {
    Objects.requireNonNull(type);
    Objects.requireNonNull(platform);
    validateVersion(version);
  }

  public static void validateVersion(String v) {
    if (v == null || !v.matches("[0-9][A-Za-z0-9._+-]{0,79}") || v.endsWith("."))
      throw new IllegalArgumentException("Invalid exact version: " + v);
  }

  public String key() {
    return type.name().toLowerCase(java.util.Locale.ROOT) + "-" + version + "-" + platform.key();
  }
}
