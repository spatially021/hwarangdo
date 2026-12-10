package hwarangdo.manager.domain;

import java.util.*;

public record ReleaseManifest(String version, Map<PackageId.Type, PackageManifest> packages) {
  public ReleaseManifest {
    PackageId.validateVersion(version);
    packages = Map.copyOf(packages);
    if (!packages.keySet().equals(EnumSet.allOf(PackageId.Type.class)))
      throw new IllegalArgumentException("Release must pin compiler, SDK and LLVM");
    Platform platform = packages.get(PackageId.Type.COMPILER).id().platform();
    packages.forEach(
        (type, p) -> {
          if (p.id().type() != type || !p.id().platform().equals(platform))
            throw new IllegalArgumentException("Inconsistent package identity");
        });
  }
}
