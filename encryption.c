#include "encryption.h"
#include <fcntl.h>


#define AES_256_KEY_LEN 32
#define GCM_IV_LEN      12
int generate_symmetric_params(unsigned char key[AES_256_KEY_LEN],
                              unsigned char iv[GCM_IV_LEN]) {
    if (RAND_bytes(key, AES_256_KEY_LEN) != 1) {
        ERR_print_errors_fp(stderr);
        return 0;
    }

    if (RAND_bytes(iv, GCM_IV_LEN) != 1) {
        ERR_print_errors_fp(stderr);
        OPENSSL_cleanse(key, AES_256_KEY_LEN); // wipe key on partial failure
        return 0;
    }

    return 1;
}

//
EVP_PKEY* generate_rsa_key(unsigned int bits){
    // Generates an RSA keypair with the standard public exponent (65537)
    EVP_PKEY *pkey = EVP_RSA_gen(bits);
    if (!pkey) {
        ERR_print_errors_fp(stderr);
    }
    return pkey;
}

EVP_PKEY *asymmetric_encryption_init(char *pub_path, char *priv_path) {
    FILE *pub_fp = fopen(pub_path, "r");
    FILE *priv_fp = fopen(priv_path, "r");
    if (pub_fp == nullptr || priv_fp == nullptr) {
        if(pub_fp != nullptr){
            fclose(pub_fp);
        }
        if(priv_fp != nullptr){
            fclose(priv_fp);
        }
        pub_fp = fopen(pub_path, "w");
        priv_fp = fopen(priv_path, "w");
        EVP_PKEY *p = generate_rsa_key(SERVER_KEY_LEN);
        PEM_write_PUBKEY(pub_fp, p);
        PEM_write_PrivateKey(priv_fp, p, nullptr, nullptr, 0, nullptr, nullptr);
        fclose(pub_fp);
        fclose(priv_fp);
        return p;
    }
    EVP_PKEY *p = PEM_read_PrivateKey(priv_fp, nullptr, nullptr, nullptr);
    fclose(pub_fp);
    fclose(priv_fp);
    return p;

}

unsigned char *encrypt_symmetric_key(EVP_PKEY *pkey, char* symmetric_key, size_t symmetric_key_len, size_t *encrypted_key_len){
    EVP_PKEY_CTX *ctx = EVP_PKEY_CTX_new(pkey, NULL);
    EVP_PKEY_encrypt_init(ctx);
    EVP_PKEY_CTX_set_rsa_padding(ctx, RSA_PKCS1_OAEP_PADDING);
    EVP_PKEY_CTX_set_rsa_oaep_md(ctx, EVP_sha256());
    //Getting len of buffer
    EVP_PKEY_encrypt(ctx, NULL, encrypted_key_len, symmetric_key, symmetric_key_len);
    //mallocing buffer
    unsigned char *encrypted_key = OPENSSL_malloc(*encrypted_key_len);
    EVP_PKEY_encrypt(ctx, encrypted_key, encrypted_key_len, symmetric_key, symmetric_key_len);
    EVP_PKEY_CTX_free(ctx);
    return encrypted_key;
}

unsigned char *decrypt_symmetric_key(EVP_PKEY *pkey, unsigned char* symmetric_key, size_t *symmetric_key_len, size_t encrypted_key_len){
    EVP_PKEY_CTX *ctx = EVP_PKEY_CTX_new(pkey, NULL);
    EVP_PKEY_encrypt_init(ctx);
}

int main(){
    asymmetric_encryption_init("test_pub.pem", "test_priv.pem");
    return 0;
}
