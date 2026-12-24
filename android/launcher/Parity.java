package dev.wess.phoenix.launcher;

import java.io.*;
import java.security.*;
import java.util.*;

final class Parity {
    static final String PACKAGE = "com.discord";
    static final String SIGNER = "7b6506531613d474db899500b2d5fb42e6138caee70cf912d85dda9ead6c3ddf";
    static final long BYTES = 87713905L + 146091777 + 24914 + 3815298 + 11362891 + 6992309;
    static final int API = 33;
    static final int VERSION = 359024;

    static boolean compatible(int api, String[] supported) {
        return api >= API && Arrays.asList(supported).contains("arm64-v8a");
    }

    static String hex(byte[] bytes) {
        StringBuilder text = new StringBuilder();
        for (byte b : bytes) {
            text.append(Character.forDigit((b & 255) >> 4, 16));
            text.append(Character.forDigit(b & 15, 16));
        }
        return text.toString();
    }

    private final Set<String> remaining = new HashSet<>();
    private long size;

    Parity(InputStream manifest) throws IOException {
        try (BufferedReader reader = new BufferedReader(new InputStreamReader(manifest, "UTF-8"))) {
            String line;
            while ((line = reader.readLine()) != null) {
                if (!line.matches("[a-f0-9]{64}  dist/android/replace/[a-z0-9_.]+\\.apk")
                        || !remaining.add(line.substring(0, 64))) {
                    throw new IOException("Повреждён манифест parity-v30");
                }
            }
        }
        if (remaining.size() != 6) throw new IOException("Неполный манифест");
    }

    void verify(InputStream input, OutputStream output) throws IOException, NoSuchAlgorithmException {
        if (input == null) throw new IOException("Не удалось открыть APK");
        MessageDigest sha = MessageDigest.getInstance("SHA-256");
        byte[] buffer = new byte[128 * 1024];
        int n;
        while ((n = input.read(buffer)) != -1) {
            size += n;
            if (size > BYTES) throw new IOException("Размер комплекта превышает parity-v30");
            sha.update(buffer, 0, n);
            if (output != null) output.write(buffer, 0, n);
        }
        if (!remaining.remove(hex(sha.digest()))) throw new IOException("Другой или повторный APK");
    }

    void finish() throws IOException {
        if (!remaining.isEmpty() || size != BYTES) throw new IOException("Неполный комплект parity-v30");
    }
}
