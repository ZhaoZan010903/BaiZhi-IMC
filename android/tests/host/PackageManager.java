package android.content.pm;

public final class PackageManager {
    public static final class NameNotFoundException extends Exception {}
    public static final class Info {public long lastUpdateTime=1;}
    public Info getPackageInfo(String name,int flags) throws NameNotFoundException {return new Info();}
}
