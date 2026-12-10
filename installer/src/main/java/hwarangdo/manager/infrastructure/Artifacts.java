package hwarangdo.manager.infrastructure;

import hwarangdo.manager.domain.*;
import java.io.*;
import java.net.*;
import java.net.http.*;
import java.nio.file.*;
import java.time.Duration;
import java.util.*;
import java.util.zip.GZIPInputStream;
import org.apache.commons.compress.archivers.tar.*;
import org.apache.commons.compress.archivers.zip.*;

public final class Artifacts {
  private static final long LIMIT = 32L * 1024 * 1024 * 1024;
  private HttpClient http;

  private HttpClient http() {
    if (http == null) {
      http =
          HttpClient.newBuilder()
              .connectTimeout(Duration.ofSeconds(30))
              .followRedirects(HttpClient.Redirect.NEVER)
              .build();
    }
    return http;
  }

  public InputStream open(URI uri) throws IOException, InterruptedException {
    if ("file".equals(uri.getScheme())) return Files.newInputStream(Path.of(uri));
    for (int i = 0; i < 5; i++) {
      if (!"https".equals(uri.getScheme()) || uri.getUserInfo() != null)
        throw new IOException("Only HTTPS downloads allowed");
      var r =
          http()
              .send(
                  HttpRequest.newBuilder(uri).timeout(Duration.ofMinutes(10)).GET().build(),
                  HttpResponse.BodyHandlers.ofInputStream());
      if (r.statusCode() == 200) return r.body();
      r.body().close();
      if (r.statusCode() >= 300
          && r.statusCode() < 400
          && r.headers().firstValue("location").isPresent()) {
        uri = uri.resolve(r.headers().firstValue("location").get());
        continue;
      }
      throw new IOException("HTTP " + r.statusCode() + " for " + uri);
    }
    throw new IOException("Too many redirects");
  }

  public String metadata(URI uri) throws IOException, InterruptedException {
    try (var in = open(uri)) {
      byte[] b = in.readNBytes(4 * 1024 * 1024 + 1);
      if (b.length > 4 * 1024 * 1024) throw new IOException("Manifest too large");
      return new String(b, java.nio.charset.StandardCharsets.UTF_8);
    }
  }

  public void install(PackageManifest m, Path stage) throws IOException, InterruptedException {
    Files.createDirectory(stage);
    Path archive = stage.resolve("archive");
    Path data = stage.resolve("data");
    Files.createDirectory(data);
    try (var in = open(m.url());
        var out = Files.newOutputStream(archive, StandardOpenOption.CREATE_NEW)) {
      copy(in, out, LIMIT);
    }
    if (!Store.sha(archive).equals(m.sha256()))
      throw new IOException("SHA-256 mismatch: " + m.id().key());
    extract(archive, data, m.format());
    Files.delete(archive);
  }

  private static long copy(InputStream in, OutputStream out, long max) throws IOException {
    byte[] b = new byte[65536];
    long count = 0;
    int n;
    while ((n = in.read(b)) != -1) {
      count += n;
      if (count > max) throw new IOException("Archive/download size limit exceeded");
      out.write(b, 0, n);
    }
    return count;
  }

  public static void extract(Path archive, Path dest, String format) throws IOException {
    Store.checkAncestors(dest);
    try (var paths = Files.list(dest)) {
      if (paths.findAny().isPresent())
        throw new IOException("Extraction destination must be empty");
    }
    Set<String> names = new HashSet<>();
    long total = 0;
    int count = 0;
    if (format.equals("zip")) {
      try (var zip = ZipFile.builder().setPath(archive).get()) {
        var entries = zip.getEntries();
        while (entries.hasMoreElements()) {
          var e = entries.nextElement();
          if (++count > 250000) throw new IOException("Too many archive entries");
          int mode = e.getUnixMode() & 0170000;
          if (e.isUnixSymlink()
              || (mode != 0 && mode != 0100000 && mode != 0040000)
              || !zip.canReadEntryData(e))
            throw new IOException("Unsupported ZIP entry: " + e.getName());
          try (var in = zip.getInputStream(e)) {
            total +=
                write(
                    dest, e.getName(), e.isDirectory(), in, names, LIMIT - total, e.getUnixMode());
          }
        }
      }
    } else if (format.equals("tar.gz")) {
      try (var tar =
          new TarArchiveInputStream(new GZIPInputStream(Files.newInputStream(archive)))) {
        TarArchiveEntry e;
        while ((e = tar.getNextEntry()) != null) {
          if (++count > 250000) throw new IOException("Too many archive entries");
          if (e.isSymbolicLink() || e.isLink() || e.isSparse() || (!e.isFile() && !e.isDirectory()))
            throw new IOException("Unsupported TAR entry: " + e.getName());
          total +=
              write(dest, e.getName(), e.isDirectory(), tar, names, LIMIT - total, e.getMode());
        }
      }
    } else throw new IOException("Unknown archive format");
    if (Store.inventory(dest).isEmpty()) throw new IOException("Empty package");
  }

  private static long write(
      Path dest,
      String name,
      boolean directory,
      InputStream in,
      Set<String> names,
      long limit,
      int mode)
      throws IOException {
    if (directory && name.endsWith("/")) name = name.substring(0, name.length() - 1);
    Path path = Store.safeRelative(dest, name);
    if (!names.add(name.toLowerCase(Locale.ROOT)))
      throw new IOException("Duplicate or case-colliding archive path: " + name);
    if (directory) {
      Files.createDirectories(path);
      return 0;
    }
    Files.createDirectories(path.getParent());
    long n;
    try (var out = Files.newOutputStream(path, StandardOpenOption.CREATE_NEW)) {
      n = copy(in, out, limit);
    }
    if ((mode & 0111) != 0
        && !System.getProperty("os.name").toLowerCase(Locale.ROOT).contains("win")) {
      if (!path.toFile().setExecutable(true, true))
        throw new IOException("Cannot set executable: " + path);
    }
    return n;
  }
}
