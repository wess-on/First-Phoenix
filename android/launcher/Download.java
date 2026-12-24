package dev.wess.phoenix.launcher;

import java.io.*;
import java.net.*;
import java.util.function.IntConsumer;
import java.util.zip.*;
import javax.net.ssl.HttpsURLConnection;

final class Download {
    static final class SourceError extends IOException {
        SourceError(String message) { super(message); }
    }

    interface Sink {
        void write(int index, InputStream part) throws Exception;
    }

    static URL url(String address) throws IOException {
        URL url;
        try {
            url = new URI(address.trim()).toURL();
        } catch (Exception invalid) {
            throw new IOException("Вставьте прямую ссылку HTTPS на ZIP.");
        }
        if (!"https".equals(url.getProtocol()) || url.getHost().isEmpty()
                || url.getUserInfo() != null || url.getRef() != null
                || url.getPath().startsWith("/channels/")) {
            throw new IOException("Нужна HTTPS-ссылка на файл, а не на сообщение.");
        }
        return url;
    }

    static void fetch(URL url, Sink sink, IntConsumer progress) throws Exception {
        for (int i = 0; i < 6; i++) {
            HttpsURLConnection conn = (HttpsURLConnection) url.openConnection();
            conn.setInstanceFollowRedirects(false);
            conn.setConnectTimeout(15000);
            conn.setReadTimeout(25000);
            conn.setUseCaches(false);
            conn.setRequestProperty("Accept-Encoding", "identity");
            try {
                int code = conn.getResponseCode();
                if (code >= 300 && code < 400 && conn.getHeaderField("Location") != null) {
                    url = url(new URL(url, conn.getHeaderField("Location")).toExternalForm());
                    continue;
                }
                if (code == 410) throw new SourceError("Ссылка на архив истекла. Дождитесь обновления источника.");
                if (code == 503) throw new SourceError("Источник обновлений пока недоступен.");
                if (code != 200) throw new IOException("HTTP " + code + ". Скопируйте свежую ссылку на вложение.");
                if (conn.getContentLengthLong() > Parity.BYTES + 1048576)
                    throw new IOException("Файл слишком большой.");
                try (InputStream stream = conn.getInputStream()) {
                    unpack(stream, sink, progress);
                }
                return;
            } finally {
                conn.disconnect();
            }
        }
        throw new IOException("Слишком много перенаправлений.");
    }

    static void unpack(InputStream source, Sink sink, IntConsumer progress) throws Exception {
        InputStream counted = new FilterInputStream(source) {
            long readBytes;
            int last = -1;
            @Override public int read(byte[] b, int off, int len) throws IOException {
                if (Thread.currentThread().isInterrupted()) throw new InterruptedIOException();
                int n = super.read(b, off, len);
                if (n > 0) readBytes += n;
                if (readBytes > Parity.BYTES + 1048576) throw new IOException("Файл слишком большой.");
                int percent = (int)Math.min(99, readBytes * 100 / Parity.BYTES);
                if (percent != last) progress.accept(last = percent);
                return n;
            }
        };
        try (ZipInputStream zip = new ZipInputStream(new BufferedInputStream(counted, 131072))) {
            for (int i = 0; i < 6; i++) {
                ZipEntry entry = zip.getNextEntry();
                if (entry == null || !entry.getName().matches("[a-z0-9_.]+\\.apk"))
                    throw new IOException("В ZIP нужны шесть APK parity-v30 без подпапок.");
                sink.write(i, zip);
            }
            if (zip.getNextEntry() != null) throw new IOException("В архиве есть лишние файлы.");
        }
    }
}
