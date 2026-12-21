package com.totkrecompandroid;

import android.content.ContentResolver;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import java.io.IOException;
import java.io.FileInputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.channels.FileChannel;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

/** Read-only PFS0 inspection. Call on a worker thread. No keys or extraction. */
public final class NspInspector {
    private NspInspector() {}
    public static final class Entry {
        public final String name;
        public final long size;
        Entry(String name, long size) { this.name = name; this.size = size; }
    }
    private static ByteBuffer read(FileChannel ch, int size) throws IOException {
        ByteBuffer b = ByteBuffer.allocate(size).order(ByteOrder.LITTLE_ENDIAN);
        while (b.hasRemaining()) {
            if (ch.read(b) <= 0) throw new IOException("Truncated NSP metadata");
        }
        b.flip();
        return b;
    }
    public static List<Entry> inspect(ContentResolver resolver, Uri uri) throws IOException {
        ParcelFileDescriptor fd = resolver.openFileDescriptor(uri, "r");
        if (fd == null) throw new IOException("Cannot open NSP");
        try (FileInputStream in = new ParcelFileDescriptor.AutoCloseInputStream(fd)) {
            FileChannel ch = in.getChannel();
            long size = ch.size();
            ByteBuffer h = read(ch, 16);
            if (h.getInt() != 0x30534650) throw new IOException("Not PFS0");
            int count = h.getInt(), strings = h.getInt();
            if (count < 0 || count > 100000 || strings < 0 || strings > 16777216)
                throw new IOException("Invalid NSP metadata size");
            long start = 16L + 24L * count + strings;
            if (start > size) throw new IOException("Truncated NSP");
            ByteBuffer entries = read(ch, count * 24);
            ByteBuffer names = read(ch, strings);
            List<Entry> result = new ArrayList<>();
            for (int i = 0; i < count; i++) {
                long offset = entries.getLong(), length = entries.getLong();
                int nameOffset = entries.getInt();
                entries.getInt();
                if (offset < 0 || length < 0 || offset > size - start ||
                    length > size - start - offset || nameOffset < 0 || nameOffset >= strings)
                    throw new IOException("Invalid NSP entry");
                int end = nameOffset;
                while (end < strings && names.get(end) != 0) end++;
                if (end == strings) throw new IOException("Unterminated NSP name");
                String name = new String(names.array(), nameOffset, end - nameOffset,
                    java.nio.charset.StandardCharsets.UTF_8);
                result.add(new Entry(name, length));
            }
            return Collections.unmodifiableList(result);
        }
    }
}
