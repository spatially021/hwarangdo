package hwarangdo.manager.domain;

import java.util.*;

public record DesiredState(String active, Map<String, ReleaseManifest> releases) {
  public DesiredState {
    releases = Map.copyOf(releases);
    if (!active.isEmpty() && !releases.containsKey(active))
      throw new IllegalArgumentException("Unknown active release");
  }

  public static DesiredState from(InstallationState current) {
    Map<String, ReleaseManifest> manifests = new TreeMap<>();
    current.releases().forEach((v, r) -> manifests.put(v, r.manifest(v)));
    return new DesiredState(current.active(), manifests);
  }
}
