package hwarangdo.manager.infrastructure;

import java.util.List;
import org.graalvm.nativeimage.Platform;
import org.graalvm.nativeimage.Platforms;
import org.graalvm.nativeimage.StackValue;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CFunction;
import org.graalvm.nativeimage.c.struct.CPointerTo;
import org.graalvm.nativeimage.c.type.CIntPointer;
import org.graalvm.nativeimage.c.type.VoidPointer;
import org.graalvm.word.PointerBase;

/**
 * Native Image's Windows narrow argv can corrupt non-ASCII paths. Read Win32 UTF-16 argv instead.
 */
@Platforms(Platform.WINDOWS.class)
@CContext(WindowsCommandLine.Headers.class)
public final class WindowsCommandLine {
  private WindowsCommandLine() {}

  public static class Headers implements CContext.Directives {
    @Override
    public List<String> getHeaderFiles() {
      return List.of("<windows.h>", "<shellapi.h>");
    }

    @Override
    public List<String> getLibraries() {
      return List.of("Shell32");
    }
  }

  @CPointerTo(nameOfCType = "WCHAR")
  interface WideString extends PointerBase {
    char read(int index);
  }

  @CPointerTo(nameOfCType = "LPWSTR")
  interface WideArguments extends PointerBase {
    WideString read(int index);
  }

  @CFunction("GetCommandLineW")
  private static native WideString commandLine();

  @CFunction("CommandLineToArgvW")
  private static native WideArguments arguments(WideString line, CIntPointer count);

  @CFunction("LocalFree")
  private static native VoidPointer free(WideArguments args);

  public static String[] read() {
    CIntPointer count = StackValue.get(CIntPointer.class);
    WideArguments args = arguments(commandLine(), count);
    if (args.isNull())
      throw new IllegalStateException("Unable to read Windows UTF-16 command line");
    try {
      int size = count.read();
      if (size < 1 || size > 32768) throw new IllegalStateException("Invalid Windows command line");
      String[] result = new String[size - 1];
      for (int i = 1; i < size; i++) {
        WideString argument = args.read(i);
        StringBuilder value = new StringBuilder();
        for (int index = 0; ; index++) {
          if (index > 32768) throw new IllegalStateException("Windows argument too long");
          char c = argument.read(index);
          if (c == 0) break;
          value.append(c);
        }
        result[i - 1] = value.toString();
      }
      return result;
    } finally {
      free(args);
    }
  }
}
