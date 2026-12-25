package android.content;

import android.content.pm.PackageManager;
import android.content.res.AssetManager;
import java.io.File;
import java.io.IOException;
import java.nio.file.Files;

/** Only the host test compiles these small file adapters. Bridge.java stays intact. */
public final class Context {
    private final File root;
    private final AssetManager assets;
    private final SharedPreferences prefs=new SharedPreferences();

    public Context(File work,File dictionary,File otherAssets) throws IOException {
        // The recovery test intentionally corrupts a copy of baizhi.lex.
        // Never give the native code the path of the original asset.
        root=Files.createDirectory(work.toPath().resolve("临时档案")).toFile();
        assets=new AssetManager(dictionary,otherAssets);
    }
    public File getNoBackupFilesDir(){return root;}
    public AssetManager getAssets(){return assets;}
    public String getPackageName(){return "im.baizhi.hosttest";}
    public PackageManager getPackageManager(){return new PackageManager();}
    public SharedPreferences getSharedPreferences(String name,int mode){return prefs;}
}
