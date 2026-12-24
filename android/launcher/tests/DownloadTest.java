package dev.wess.phoenix.launcher;

import java.io.*;
import java.util.*;

public final class DownloadTest {
    static void verify(InputStream input) throws Exception {
        Parity check = new Parity(new FileInputStream("android/launcher/assets/parity-v30.sha256"));
        Download.unpack(input, (i, stream) -> check.verify(stream, null), i -> {});
        check.finish();
    }

    public static void main(String[] args) throws Exception {
        String signed = "https://cdn.discordapp.com/attachments/1/2/file.zip?ex=3&is=4&hm=5";
        if (!Download.url(signed).toString().equals(signed)) throw new AssertionError();
        for (String invalid : Arrays.asList("file:///tmp/test", "http://example.org/a",
                "https://discord.com/channels/1/2", "https://user:pass@example.org")) {
            try {
                Download.url(invalid);
                throw new AssertionError();
            } catch (IOException expected) {}
        }
        try (FileInputStream file = new FileInputStream(args[0])) { verify(file); }
        byte[] truncated;
        try (FileInputStream file = new FileInputStream(args[0])) { truncated = file.readNBytes(65536); }
        for (byte[] bytes : Arrays.asList(truncated, "<html>".getBytes())) {
            try {
                verify(new ByteArrayInputStream(bytes));
                throw new AssertionError();
            } catch (IOException expected) {}
        }
        System.out.println("Download checks OK");
    }
}
