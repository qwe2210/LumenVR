package studio.lumen.bridge;
import android.security.keystore.*;
import java.security.*;
import java.security.spec.ECGenParameterSpec;

final class Identity {
    private static final String name="studio.lumen.bridge.direct.sign.v1";
    static synchronized KeyPair device()throws Exception{
        KeyStore store=KeyStore.getInstance("AndroidKeyStore");store.load(null);
        if(store.containsAlias(name))return new KeyPair(store.getCertificate(name).getPublicKey(),(PrivateKey)store.getKey(name,null));
        KeyPairGenerator gen=KeyPairGenerator.getInstance(KeyProperties.KEY_ALGORITHM_EC,"AndroidKeyStore");
        gen.initialize(new KeyGenParameterSpec.Builder(name,KeyProperties.PURPOSE_SIGN)
                .setAlgorithmParameterSpec(new ECGenParameterSpec("secp256r1"))
                .setDigests(KeyProperties.DIGEST_SHA256).build());
        return gen.generateKeyPair();
    }
}
