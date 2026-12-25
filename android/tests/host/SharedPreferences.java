package android.content;

import java.util.HashMap;

/** Asset timestamps for a single test run. No system preferences are accessed. */
public final class SharedPreferences {
    private final HashMap<String,Long> data=new HashMap<>();
    public long getLong(String key,long absent){return data.getOrDefault(key,absent);}
    public SharedPreferences edit(){return this;}
    public SharedPreferences putLong(String key,long value){data.put(key,value);return this;}
    public SharedPreferences remove(String key){data.remove(key);return this;}
    public void apply(){}
    public boolean commit(){return true;}
}
