package hwarangdo.manager.infrastructure;

import hwarangdo.manager.domain.*;
import java.io.*;
import java.net.URI;
import java.util.*;

public final class ReleaseRepository {
  public static final URI DEFAULT_BASE =
      URI.create("https://raw.githubusercontent.com/spatially021/hwarangdo/release-index/");

  private final URI base;
  private final Platform platform;
  private final Artifacts artifacts;

  public ReleaseRepository(URI base, Platform platform, Artifacts artifacts) {
    if (base == null
        || !Set.of("file", "https").contains(base.getScheme())
        || !base.toString().endsWith("/"))
      throw new IllegalArgumentException(
          "Repository must be a file/HTTPS directory URI ending in /");
    this.base = base;
    this.platform = platform;
    this.artifacts = artifacts;
  }

  public String latest() throws IOException, InterruptedException {
    String v =
        TomlCodec.required(
            TomlCodec.parse(artifacts.metadata(base.resolve("index.toml"))), "stable");
    PackageId.validateVersion(v);
    return v;
  }

  public ReleaseManifest release(String version) throws IOException, InterruptedException {
    PackageId.validateVersion(version);
    URI uri = base.resolve("releases/" + version + ".toml");
    var t = TomlCodec.parse(artifacts.metadata(uri));
    if (!version.equals(TomlCodec.required(t, "version")))
      throw new IOException("Release identity mismatch");
    var platforms = TomlCodec.table(t, "artifacts");
    if (!platforms.contains(platform.key())) {
      throw new IOException("Release " + version + " has no package for " + platform.key());
    }
    var p = TomlCodec.table(platforms, platform.key());
    Map<PackageId.Type, PackageManifest> packages = new EnumMap<>(PackageId.Type.class);
    for (var type : PackageId.Type.values())
      packages.put(
          type,
          TomlCodec.manifest(
              TomlCodec.table(p, type.name().toLowerCase(Locale.ROOT)), type, platform, uri));
    return new ReleaseManifest(version, packages);
  }
}
