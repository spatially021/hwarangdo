package hwarangdo.manager.domain;

import java.net.URI;
import java.util.*;

public record PackageManifest(PackageId id, URI url, String sha256, String format) {
  public PackageManifest {
    Objects.requireNonNull(id);
    Objects.requireNonNull(url);
    if (!Set.of("https", "file").contains(url.getScheme()) || url.getUserInfo() != null)
      throw new IllegalArgumentException("Only HTTPS and local file artifacts are supported");
    if (sha256 == null || !sha256.matches("[0-9a-f]{64}"))
      throw new IllegalArgumentException("Invalid SHA-256");
    if (!Set.of("zip", "tar.gz").contains(format))
      throw new IllegalArgumentException("Unsupported archive format");
  }
}
