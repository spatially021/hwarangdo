package hwarangdo.manager.infrastructure;

import static java.nio.file.LinkOption.NOFOLLOW_LINKS;

import hwarangdo.manager.domain.*;
import java.io.*;
import java.nio.channels.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.security.*;
import java.util.*;

public final class Store {
  public final Path root, objects, staging, state, journal, garbage;

  public Store(Path requested) throws IOException {
    root = requested.toAbsolutePath().normalize();
    if (root.getParent() == null) throw new IOException("Cannot manage filesystem root");
    checkAncestors(root);
    Files.createDirectories(root);
    checkAncestors(root);
    Path marker = root.resolve(".hrd-manager-v1");
    if (!Files.exists(marker, NOFOLLOW_LINKS)) {
      try (var entries = Files.list(root)) {
        if (entries.findAny().isPresent())
          throw new IOException("Refusing nonempty unowned root: " + root);
      }
      try {
        Files.writeString(marker, "hwarangdo-manager-v1\n", StandardOpenOption.CREATE_NEW);
      } catch (FileAlreadyExistsException ignored) {
      }
    }
    if (!Files.isRegularFile(marker, NOFOLLOW_LINKS)
        || !Files.readString(marker).equals("hwarangdo-manager-v1\n"))
      throw new IOException("Invalid ownership marker");
    objects = directory("objects");
    staging = directory("staging");
    directory("bin");
    directory("state");
    state = root.resolve("state/installed.toml");
    journal = root.resolve("state/transaction.toml");
    garbage = root.resolve("state/garbage.toml");
  }

  private Path directory(String name) throws IOException {
    Path p = root.resolve(name);
    checkAncestors(p);
    Files.createDirectories(p);
    return p;
  }

  public static void checkAncestors(Path p) throws IOException {
    for (Path a = p.toAbsolutePath(); a != null; a = a.getParent()) {
      if (Files.isSymbolicLink(a)
          || (Files.exists(a, NOFOLLOW_LINKS) && !Files.isDirectory(a, NOFOLLOW_LINKS)))
        throw new IOException("Unsafe directory: " + a);
      if (Files.exists(a, NOFOLLOW_LINKS)
          && (Files.readAttributes(
                      a, java.nio.file.attribute.BasicFileAttributes.class, NOFOLLOW_LINKS)
                  .isOther()
              || !a.toRealPath().equals(a.toRealPath(NOFOLLOW_LINKS))))
        throw new IOException("Unsafe special directory: " + a);
    }
  }

  public Path object(String id) {
    InstallationState.validateLocation(id);
    return objects.resolve(id);
  }

  public Path stage(String id) {
    InstallationState.validateLocation(id);
    return staging.resolve(id);
  }

  public static Path safeRelative(Path base, String name) throws IOException {
    if (name.isEmpty() || name.startsWith("/") || name.contains("\\") || name.contains(":"))
      throw new IOException("Unsafe path: " + name);
    for (String c : name.split("/", -1)) {
      if (c.isEmpty()
          || c.equals(".")
          || c.equals("..")
          || c.endsWith(".")
          || c.endsWith(" ")
          || c.matches("(?i)(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(\\..*)?")
          || c.chars().anyMatch(ch -> ch < 32 || "<>\"|?*".indexOf(ch) >= 0))
        throw new IOException("Unsafe path: " + name);
    }
    Path p = base.resolve(name).normalize();
    if (!p.startsWith(base) || p.equals(base)) throw new IOException("Path escape");
    return p;
  }

  public static String sha(Path path) throws IOException {
    if (!Files.isRegularFile(path, NOFOLLOW_LINKS))
      throw new IOException("Not a regular file: " + path);
    try (InputStream in = Files.newInputStream(path, NOFOLLOW_LINKS)) {
      var d = MessageDigest.getInstance("SHA-256");
      byte[] b = new byte[65536];
      int n;
      while ((n = in.read(b)) != -1) d.update(b, 0, n);
      return HexFormat.of().formatHex(d.digest());
    } catch (NoSuchAlgorithmException e) {
      throw new AssertionError(e);
    }
  }

  public static Map<String, String> inventory(Path base) throws IOException {
    checkAncestors(base);
    Map<String, String> files = new TreeMap<>();
    Set<String> folded = new HashSet<>();
    Files.walkFileTree(
        base,
        new SimpleFileVisitor<>() {
          private String relative(Path p) throws IOException {
            String rel = base.relativize(p).toString().replace('\\', '/');
            safeRelative(base, rel);
            if (!folded.add(rel.toLowerCase(Locale.ROOT)))
              throw new IOException("Case-colliding path: " + rel);
            return rel;
          }

          @Override
          public FileVisitResult preVisitDirectory(
              Path dir, java.nio.file.attribute.BasicFileAttributes attrs) throws IOException {
            checkAncestors(dir);
            if (!dir.equals(base)) relative(dir);
            return FileVisitResult.CONTINUE;
          }

          @Override
          public FileVisitResult visitFile(
              Path p, java.nio.file.attribute.BasicFileAttributes attrs) throws IOException {
            if (!attrs.isRegularFile() || Files.isSymbolicLink(p))
              throw new IOException("Special file or symlink: " + p);
            files.put(relative(p), sha(p));
            return FileVisitResult.CONTINUE;
          }
        });
    return files;
  }

  public static boolean valid(Path base, Map<String, String> files) {
    try {
      return !files.isEmpty() && inventory(base).equals(files);
    } catch (IOException e) {
      return false;
    }
  }

  public static void copyTree(Path source, Path target) throws IOException {
    for (String name : inventory(source).keySet()) {
      Path dest = safeRelative(target, name);
      Files.createDirectories(dest.getParent());
      Files.copy(safeRelative(source, name), dest, StandardCopyOption.COPY_ATTRIBUTES);
    }
  }

  public static void atomic(Path file, String data) throws IOException {
    checkAncestors(file.getParent());
    if (Files.isSymbolicLink(file)) throw new IOException("Unsafe state path");
    Path temp = Files.createTempFile(file.getParent(), ".write-", ".tmp");
    try {
      try (var ch = FileChannel.open(temp, StandardOpenOption.WRITE)) {
        var bytes = StandardCharsets.UTF_8.encode(data);
        while (bytes.hasRemaining()) ch.write(bytes);
        ch.force(true);
      }
      move(temp, file, true);
    } finally {
      Files.deleteIfExists(temp);
    }
  }

  public static void move(Path from, Path to, boolean replace) throws IOException {
    checkAncestors(from.getParent());
    checkAncestors(to.getParent());
    if (replace)
      Files.move(from, to, StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
    else Files.move(from, to, StandardCopyOption.ATOMIC_MOVE);
  }

  public void deleteId(String id) throws IOException {
    deleteTree(object(id));
    deleteTree(stage(id));
  }

  private void deleteTree(Path p) throws IOException {
    if (!Files.exists(p, NOFOLLOW_LINKS)) return;
    checkAncestors(p.getParent());
    if (Files.isSymbolicLink(p) || !Files.isDirectory(p, NOFOLLOW_LINKS))
      throw new IOException("Unsafe managed object: " + p);
    // Refuse junctions or special directories before traversing. Never follow symlinks.
    Files.walkFileTree(
        p,
        new SimpleFileVisitor<>() {
          @Override
          public FileVisitResult preVisitDirectory(
              Path d, java.nio.file.attribute.BasicFileAttributes a) throws IOException {
            checkAncestors(d);
            return FileVisitResult.CONTINUE;
          }

          @Override
          public FileVisitResult visitFile(Path f, java.nio.file.attribute.BasicFileAttributes a)
              throws IOException {
            Files.delete(f);
            return FileVisitResult.CONTINUE;
          }

          @Override
          public FileVisitResult postVisitDirectory(Path d, IOException e) throws IOException {
            if (e != null) throw e;
            Files.delete(d);
            return FileVisitResult.CONTINUE;
          }
        });
  }

  public Lock lock() throws IOException {
    Path file = root.resolve("state/manager.lock");
    if (Files.isSymbolicLink(file)) throw new IOException("Unsafe lock");
    FileChannel ch =
        FileChannel.open(file, StandardOpenOption.CREATE, StandardOpenOption.WRITE, NOFOLLOW_LINKS);
    try {
      return new Lock(ch, ch.lock());
    } catch (IOException | RuntimeException e) {
      ch.close();
      throw e;
    }
  }

  public record Lock(FileChannel channel, FileLock lock) implements AutoCloseable {
    public void close() throws IOException {
      try {
        lock.release();
      } finally {
        channel.close();
      }
    }
  }
}
