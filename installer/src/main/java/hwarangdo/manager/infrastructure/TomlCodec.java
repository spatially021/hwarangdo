package hwarangdo.manager.infrastructure;

import static java.nio.file.LinkOption.NOFOLLOW_LINKS;

import hwarangdo.manager.domain.*;
import hwarangdo.manager.domain.InstallationState.*;
import java.io.*;
import java.net.URI;
import java.nio.file.*;
import java.util.*;
import org.tomlj.*;

public final class TomlCodec {
  private TomlCodec() {}

  public static TomlParseResult parse(String data) throws IOException {
    var t = Toml.parse(data);
    if (t.hasErrors()) throw new IOException("Invalid TOML: " + t.errors());
    if (!Objects.equals(t.getLong("schema"), 1L)) throw new IOException("Unsupported schema");
    return t;
  }

  public static TomlParseResult read(Path p) throws IOException {
    if (!Files.isRegularFile(p, NOFOLLOW_LINKS)) throw new IOException("Invalid TOML file: " + p);
    return parse(Files.readString(p));
  }

  public static String q(String s) {
    return "\""
        + s.replace("\\", "\\\\")
            .replace("\"", "\\\"")
            .replace("\n", "\\n")
            .replace("\r", "\\r")
            .replace("\t", "\\t")
        + "\"";
  }

  public static String required(TomlTable t, String key) throws IOException {
    String v = t.getString(key);
    if (v == null) throw new IOException("Missing " + key);
    return v;
  }

  static TomlTable table(TomlTable t, String key) throws IOException {
    var r = t.getTable(key);
    if (r == null) throw new IOException("Missing table " + key);
    return r;
  }

  static Map<String, String> files(TomlTable t) throws IOException {
    Map<String, String> m = new TreeMap<>();
    for (String k : t.keySet()) {
      String hash = t.getString(List.of(k));
      if (hash == null || !hash.matches("[0-9a-f]{64}")) throw new IOException("Invalid file hash");
      m.put(k, hash);
    }
    return m;
  }

  public static PackageManifest manifest(
      TomlTable t, PackageId.Type type, Platform platform, URI base) throws IOException {
    URI uri = URI.create(required(t, "url"));
    if (base != null) uri = base.resolve(uri);
    if (base != null && "https".equals(base.getScheme()) && !"https".equals(uri.getScheme()))
      throw new IOException("Remote repository cannot reference local files");
    return new PackageManifest(
        new PackageId(type, required(t, "version"), platform),
        uri,
        required(t, "sha256"),
        required(t, "format"));
  }

  public static InstallationState load(Store s, Platform platform) throws IOException {
    if (!Files.exists(s.state, NOFOLLOW_LINKS)) return InstallationState.empty();
    var t = read(s.state);
    if (!required(t, "platform").equals(platform.key()))
      throw new IOException("Installation belongs to another platform");
    Map<String, InstalledRelease> releases = new TreeMap<>();
    TomlTable rt = table(t, "releases");
    for (String v : rt.keySet()) {
      TomlTable r = rt.getTable(List.of(v));
      Map<PackageId.Type, InstalledPackage> packages = new EnumMap<>(PackageId.Type.class);
      for (var type : PackageId.Type.values()) {
        var p = table(r, type.name().toLowerCase(Locale.ROOT));
        packages.put(
            type,
            new InstalledPackage(
                manifest(p, type, platform, null),
                required(p, "location"),
                files(table(p, "files"))));
      }
      releases.put(
          v, new InstalledRelease(required(r, "prefix"), packages, files(table(r, "files"))));
    }
    return new InstallationState(required(t, "generation"), required(t, "active"), releases);
  }

  private static void field(StringBuilder b, String key, String val) {
    b.append(key).append(" = ").append(q(val)).append('\n');
  }

  private static void appendFiles(StringBuilder b, String header, Map<String, String> files) {
    b.append('[').append(header).append("]\n");
    new TreeMap<>(files).forEach((k, v) -> field(b, q(k), v));
  }

  public static String encode(InstallationState s, Platform platform) {
    StringBuilder b = new StringBuilder("schema = 1\n");
    field(b, "generation", s.generation());
    field(b, "active", s.active());
    field(b, "platform", platform.key());
    b.append("[releases]\n");
    new TreeMap<>(s.releases())
        .forEach(
            (v, r) -> {
              String h = "releases." + q(v);
              b.append('[').append(h).append("]\n");
              field(b, "prefix", r.prefix());
              appendFiles(b, h + ".files", r.files());
              r.packages()
                  .forEach(
                      (type, p) -> {
                        String ph = h + "." + type.name().toLowerCase(Locale.ROOT);
                        b.append('[').append(ph).append("]\n");
                        var m = p.manifest();
                        field(b, "version", m.id().version());
                        field(b, "url", m.url().toString());
                        field(b, "sha256", m.sha256());
                        field(b, "format", m.format());
                        field(b, "location", p.location());
                        appendFiles(b, ph + ".files", p.files());
                      });
            });
    return b.toString();
  }

  public static String ids(Collection<String> ids) {
    return "[" + String.join(",", ids.stream().sorted().map(TomlCodec::q).toList()) + "]";
  }

  public static Set<String> ids(TomlTable t, String key) throws IOException {
    var a = t.getArray(key);
    if (a == null) throw new IOException("Missing " + key);
    Set<String> result = new HashSet<>();
    for (int i = 0; i < a.size(); i++) {
      String id = a.getString(i);
      InstallationState.validateLocation(id);
      result.add(id);
    }
    return result;
  }
}
