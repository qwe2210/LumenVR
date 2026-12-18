package studio.lumen.bridge;
import java.io.*;
import java.util.Arrays;
import java.math.BigInteger;
import java.security.*;
import java.security.interfaces.ECPublicKey;
import java.security.spec.*;
import javax.crypto.*;
import javax.crypto.spec.*;

/** Shared with the JVM protocol tests. The mode is part of the authenticated transcript. */
public final class Handshake {
    public static final int USB=1, LAN=2, DIRECT=3;
    public final SecretKeySpec key;
    public final byte[] transcript;
    static byte[] point(PublicKey publicKey){
        ECPoint point=((ECPublicKey)publicKey).getW();
        byte[] raw=new byte[65];raw[0]=4;
        int offset=1;
        for(BigInteger value:new BigInteger[]{point.getAffineX(),point.getAffineY()}){
            byte[] b=value.toByteArray();int n=Math.min(32,b.length);
            System.arraycopy(b,b.length-n,raw,offset+32-n,n);offset+=32;
        }
        return raw;
    }
    public Handshake(DataInputStream in,DataOutputStream out,int mode,String credential)throws Exception{
        if(in.readInt()!=0x4c554d32||in.readUnsignedByte()!=mode)throw new IOException("Wrong host mode or protocol");
        byte[] server=new byte[65];in.readFully(server);
        if(server[0]!=4)throw new IOException("Invalid key");
        KeyPairGenerator gen=KeyPairGenerator.getInstance("EC");
        gen.initialize(new ECGenParameterSpec("secp256r1"));
        KeyPair ephemeral=gen.generateKeyPair();
        ECPoint peer=new ECPoint(new BigInteger(1,Arrays.copyOfRange(server,1,33)),
                                 new BigInteger(1,Arrays.copyOfRange(server,33,65)));
        PublicKey remote=KeyFactory.getInstance("EC").generatePublic(
            new ECPublicKeySpec(peer,((ECPublicKey)ephemeral.getPublic()).getParams()));
        KeyAgreement ka=KeyAgreement.getInstance("ECDH");ka.init(ephemeral.getPrivate());ka.doPhase(remote,true);
        if(mode==LAN&&credential.length()==76){
            out.write(5);out.writeBytes(credential.substring(0,32));
            credential=credential.substring(32);
        }
        byte[] client=point(ephemeral.getPublic());out.write(client);out.flush();
        transcript=java.nio.ByteBuffer.allocate(135).putInt(0x4c554d32).put((byte)mode).put(server).put(client).array();
        byte[] salt=MessageDigest.getInstance("SHA-256").digest(transcript);
        if(mode!=DIRECT)salt=SecretKeyFactory.getInstance("PBKDF2WithHmacSHA256").generateSecret(
            new PBEKeySpec(credential.toCharArray(),salt,120000,256)).getEncoded();
        // HKDF-SHA256, one 32-byte output block.
        Mac mac=Mac.getInstance("HmacSHA256");
        mac.init(new SecretKeySpec(salt,"HmacSHA256"));
        byte[] prk=mac.doFinal(ka.generateSecret());
        mac.init(new SecretKeySpec(prk,"HmacSHA256"));mac.update(transcript);mac.update((byte)1);
        key=new SecretKeySpec(mac.doFinal(),"AES");
    }
    public byte[] hello(KeyPair identity)throws Exception{
        ByteArrayOutputStream data=new ByteArrayOutputStream();
        data.write(new byte[]{1,'h','e','l','l','o'});
        if(identity!=null){
            Signature sign=Signature.getInstance("SHA256withECDSA");
            sign.initSign(identity.getPrivate());sign.update(transcript);
            data.write(point(identity.getPublic()));data.write(sign.sign());
        }
        return data.toByteArray();
    }
}
