package studio.lumen.bridge;
import android.content.*;
import android.security.keystore.*;
import android.util.Base64;
import java.nio.charset.StandardCharsets;
import java.security.*;
import javax.crypto.*;
import javax.crypto.spec.GCMParameterSpec;
import org.json.JSONObject;

/** Device-local credentials, never sent back to the paired computer. */
final class Profile {
    static final String prefix="DIRECT-LM-";
    static final String alias="studio.lumen.bridge.wifi.v1";
    final SharedPreferences prefs;
    volatile String name,pass;
    boolean persistent;
    private SecretKey key() throws Exception {
        KeyStore store=KeyStore.getInstance("AndroidKeyStore");store.load(null);
        if(store.containsAlias(alias))return (SecretKey)store.getKey(alias,null);
        KeyGenerator gen=KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES,"AndroidKeyStore");
        gen.init(new KeyGenParameterSpec.Builder(alias,KeyProperties.PURPOSE_ENCRYPT|KeyProperties.PURPOSE_DECRYPT)
            .setBlockModes(KeyProperties.BLOCK_MODE_GCM).setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
            .setKeySize(256).build());
        return gen.generateKey();
    }
    synchronized boolean remember(String ip,String title,String token){
        if(!token.matches("[0-9a-f]{32}[A-Za-z0-9+/]{43}="))return false;
        try{
            Cipher c=Cipher.getInstance("AES/GCM/NoPadding");c.init(Cipher.ENCRYPT_MODE,key());
            c.updateAAD(ip.getBytes(StandardCharsets.UTF_8));
            return prefs.edit().putString("host."+ip,title)
                .putString("iv."+ip,Base64.encodeToString(c.getIV(),2))
                .putString("ticket."+ip,Base64.encodeToString(c.doFinal(token.getBytes(StandardCharsets.US_ASCII)),2)).commit();
        }catch(Exception e){return false;}
    }
    String ticket(String ip){
        if(!prefs.contains("ticket."+ip))return "";
        try{
            Cipher c=Cipher.getInstance("AES/GCM/NoPadding");
            c.init(Cipher.DECRYPT_MODE,key(),new GCMParameterSpec(128,Base64.decode(prefs.getString("iv."+ip,""),2)));
            c.updateAAD(ip.getBytes(StandardCharsets.UTF_8));
            return new String(c.doFinal(Base64.decode(prefs.getString("ticket."+ip,""),2)),StandardCharsets.US_ASCII);
        }catch(Exception ignored){return "";}
    }
    void forget(String ip){prefs.edit().remove("host."+ip).remove("iv."+ip).remove("ticket."+ip).apply();}
    Profile(Context context) {
        prefs=context.getSharedPreferences("wireless",Context.MODE_PRIVATE);
        try{
            if(prefs.contains("cipher")){
                Cipher c=Cipher.getInstance("AES/GCM/NoPadding");
                c.init(Cipher.DECRYPT_MODE,key(),new GCMParameterSpec(128,Base64.decode(prefs.getString("nonce",""),0)));
                JSONObject o=new JSONObject(new String(c.doFinal(Base64.decode(prefs.getString("cipher",""),0)),StandardCharsets.UTF_8));
                name=o.getString("name");pass=o.getString("pass");persistent=true;
                android.util.Log.i("Lumen","Saved network profile loaded");return;
            }
        }catch(Exception e){android.util.Log.w("Lumen","Unable to open saved network profile");}
        SecureRandom rng=new SecureRandom();String abc="abcdefghjkmnpqrstuvwxyz23456789";
        StringBuilder p=new StringBuilder();for(int i=0;i<14;i++)p.append(abc.charAt(rng.nextInt(abc.length())));
        name="Lumen-"+Integer.toHexString(65536+rng.nextInt(65536)).substring(1);pass=p.toString();
        if(!prefs.contains("cipher"))save(name,pass);
    }
    synchronized String save(String n,String secret){
        if(n.trim().isEmpty()||n.getBytes(StandardCharsets.UTF_8).length>22||n.codePoints().anyMatch(Character::isISOControl))
            return "名称需要 1–22 个 UTF-8 字节";
        if(!secret.matches("[ -~]{8,63}"))return "密码需要 8–63 个英文字符、数字或符号";
        try{
            Cipher c=Cipher.getInstance("AES/GCM/NoPadding");c.init(Cipher.ENCRYPT_MODE,key());
            byte[] data=new JSONObject().put("name",n).put("pass",secret).toString().getBytes(StandardCharsets.UTF_8);
            boolean ok=prefs.edit().putString("nonce",Base64.encodeToString(c.getIV(),Base64.NO_WRAP))
                .putString("cipher",Base64.encodeToString(c.doFinal(data),Base64.NO_WRAP)).commit();
            if(ok){name=n;pass=secret;persistent=true;android.util.Log.i("Lumen","Encrypted network profile saved");return "";}
        }catch(Exception e){android.util.Log.w("Lumen","Profile save "+e.getClass().getSimpleName());}
        return "未能加密保存，请在头显上重试";
    }
}
