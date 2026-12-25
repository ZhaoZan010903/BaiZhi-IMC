package android.content.res;

import java.io.*;

public final class AssetManager {
    public static final int ACCESS_STREAMING=2;
    private final File dictionary,assets;
    public AssetManager(File dictionary,File assets){this.dictionary=dictionary;this.assets=assets;}
    public InputStream open(String name,int mode) throws IOException {
        if(name.equals("baizhi.lex")) return new FileInputStream(dictionary);
        if(name.equals("t9.lex") || name.equals("wubi.lex")) return new FileInputStream(new File(assets,name));
        throw new IOException("Unexpected host asset "+name);
    }
}
