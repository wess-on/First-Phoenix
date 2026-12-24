package dev.wess.phoenix.launcher;

import java.io.*;
import java.util.*;

public final class ParityTest {
    public static void main(String[] args) throws Exception {
        if (Parity.compatible(32, new String[]{"arm64-v8a"})
                || Parity.compatible(34, new String[]{"x86_64"})
                || !Parity.compatible(33, new String[]{"arm64-v8a"})) throw new AssertionError();
        File[] files = new File(args[0]).listFiles((dir, name) -> name.endsWith(".apk"));
        if (files == null || files.length != 6) throw new AssertionError();
        Collections.reverse(Arrays.asList(files));
        Parity check = new Parity(new FileInputStream("android/launcher/assets/parity-v30.sha256"));
        for (File file : files) {
            try (InputStream input = new FileInputStream(file)) { check.verify(input, null); }
        }
        check.finish();
        Parity bad = new Parity(new FileInputStream("android/launcher/assets/parity-v30.sha256"));
        try {
            bad.verify(new ByteArrayInputStream(new byte[]{1, 2, 3}), null);
            throw new AssertionError();
        } catch (IOException expected) {}
        try {
            bad.finish();
            throw new AssertionError();
        } catch (IOException expected) {}
        System.out.println("Parity checks OK");
    }
}
