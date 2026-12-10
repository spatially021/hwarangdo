package hwarangdo.manager.domain;

import java.util.*;

public record InstallationState(
    String generation, String active, Map<String, InstalledRelease> releases) {
  public record InstalledPackage(
      PackageManifest manifest, String location, Map<String, String> files) {
    public InstalledPackage {
      Objects.requireNonNull(manifest);
      validateLocation(location);
      files = Map.copyOf(files);
    }
  }

  public record InstalledRelease(
      String prefix, Map<PackageId.Type, InstalledPackage> packages, Map<String, String> files) {
    public InstalledRelease {
      validateLocation(prefix);
      packages = Map.copyOf(packages);
      files = Map.copyOf(files);
      if (!packages.keySet().equals(EnumSet.allOf(PackageId.Type.class)))
        throw new IllegalArgumentException("Incomplete installed release");
      packages.forEach(
          (t, p) -> {
            if (t != p.manifest().id().type())
              throw new IllegalArgumentException("Package type mismatch");
          });
    }

    public ReleaseManifest manifest(String version) {
      Map<PackageId.Type, PackageManifest> result = new EnumMap<>(PackageId.Type.class);
      packages.forEach((t, p) -> result.put(t, p.manifest()));
      return new ReleaseManifest(version, result);
    }
  }

  public InstallationState {
    validateLocation(generation);
    releases = Map.copyOf(releases);
    releases.keySet().forEach(PackageId::validateVersion);
    if (!active.isEmpty() && !releases.containsKey(active))
      throw new IllegalArgumentException("Unknown active release");
  }

  public static void validateLocation(String s) {
    if (s == null || !s.matches("[0-9a-f-]{36}") || !UUID.fromString(s).toString().equals(s))
      throw new IllegalArgumentException("Invalid managed ID");
  }

  public static InstallationState empty() {
    return new InstallationState(UUID.randomUUID().toString(), "", Map.of());
  }

  public Set<String> locations() {
    Set<String> result = new HashSet<>();
    releases
        .values()
        .forEach(
            r -> {
              result.add(r.prefix());
              r.packages().values().forEach(p -> result.add(p.location()));
            });
    return result;
  }
}
