package android.util;

import java.io.*;
import java.nio.file.*;

/** Stage copies in the temporary host directory, never inside the source assets. */
public final class AtomicFile {
    private final File target,tmp;
    public AtomicFile(File file){target=file;tmp=new File(file.getPath()+".part");}
    public FileOutputStream startWrite() throws IOException {
        return new FileOutputStream(Files.createFile(tmp.toPath()).toFile());
    }
    public void finishWrite(FileOutputStream file) throws IOException {
        file.close();
        Files.move(tmp.toPath(),target.toPath(),StandardCopyOption.REPLACE_EXISTING);
    }
    public void failWrite(FileOutputStream file) throws IOException {
        file.close();
        Files.deleteIfExists(tmp.toPath());
    }
}
