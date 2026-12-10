package hwarangdo.manager.domain;

import java.util.*;

/**
 * Pure release planning: pins are immutable, and only new or explicitly repaired releases need
 * rebuilds.
 */
public final class InstallationPlanner {
  public record Plan(DesiredState desired, Set<String> rebuild) {
    public Plan {
      rebuild = Set.copyOf(rebuild);
    }
  }

  public Plan plan(DesiredState desired, InstallationState current, boolean repair) {
    Map<PackageId, PackageManifest> pins = new HashMap<>();
    for (var r : current.releases().entrySet())
      validatePins(r.getValue().manifest(r.getKey()), pins);
    Set<String> rebuild = new HashSet<>();
    for (var entry : desired.releases().entrySet()) {
      String version = entry.getKey();
      ReleaseManifest release = entry.getValue();
      if (!version.equals(release.version()))
        throw new IllegalArgumentException("Release key mismatch");
      var existing = current.releases().get(version);
      if (existing != null && !existing.manifest(version).equals(release))
        throw new IllegalArgumentException("Immutable release pin conflict: " + version);
      validatePins(release, pins);
      if (existing == null || repair) rebuild.add(version);
    }
    return new Plan(desired, rebuild);
  }

  private void validatePins(ReleaseManifest release, Map<PackageId, PackageManifest> pins) {
    for (var p : release.packages().values()) {
      var old = pins.putIfAbsent(p.id(), p);
      if (old != null && !old.equals(p))
        throw new IllegalArgumentException("Immutable package identity conflict: " + p.id().key());
    }
  }
}
