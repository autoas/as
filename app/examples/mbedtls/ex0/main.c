#include <stdio.h>
#include <stdint.h>

#include "mbedtls/base64.h"
#include "mbedtls/rsa.h"
#include "mbedtls/pk.h"
#include "mbedtls/platform.h"
#include "mbedtls/rsa.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/sha256.h"

#include <string.h>

/*
# python convert public key to der:
from cryptography.hazmat.backends import default_backend
from cryptography.hazmat.primitives.asymmetric import rsa
from cryptography.hazmat.primitives import serialization

modulus = "Paste modules here"
exponent = 65537

# convert bytes to integer with int.from_bytes
n = int(modulus, 16)
e = exponent
# construct key with parameter (e, n)
pub_key = rsa.RSAPublicNumbers(e, n).public_key(default_backend())
pubkey_der = pub_key.public_bytes(
    encoding=serialization.Encoding.DER, format=serialization.PublicFormat.SubjectPublicKeyInfo
)

print(",".join(['0x%02X'%(x) for x in pubkey_der]))

# pip install pycryptodome crypto 
from Crypto.PublicKey import RSA
N = int("N here", 16)
E = int("E here", 16)
D = int("D here", 16)

key = RSA.construct((N, E, D))

public_key = key.publickey().export_key(format="PEM")
print(public_key.decode())

private_key = key.export_key(format="PEM")
print(private_key.decode())

public_key = key.publickey().export_key(format="DER")
print(",".join(["0x%02X" % (x) for x in public_key]))

private_key = key.export_key(format="DER")
print(",".join(["0x%02X" % (x) for x in private_key]))

# mbedtls_rsa_import_raw
# mbedtls_rsa_complete
*/

#include "GEN/key.h"
#include "GEN/golden.h"

uint8_t Output[1024 * 1024];
uint8_t Output2[1024 * 1024];

int main(int argc, char *argv[]) {
  int r = -1;
  mbedtls_pk_context pk;
  mbedtls_pk_context pk_priv;
  size_t olen = 0;
  size_t olen2 = 0;
  mbedtls_entropy_context entropy;
  mbedtls_ctr_drbg_context ctr_drbg;
  static const char pers[] = "ssas";

  mbedtls_entropy_init(&entropy);
  mbedtls_pk_init(&pk);
  mbedtls_ctr_drbg_init(&ctr_drbg);

  r = mbedtls_ctr_drbg_seed(&ctr_drbg, mbedtls_entropy_func, &entropy, (const unsigned char *)pers,
                            sizeof(pers));
  if (0 == r) {
    r = mbedtls_pk_parse_public_key(&pk, PublicKey, sizeof(PublicKey));
  }
  if (0 == r) {
#ifdef USE_MBEDTLS_V3
    r = mbedtls_pk_parse_key(&pk_priv, PrivateKey, sizeof(PrivateKey), NULL, 0,
                             mbedtls_ctr_drbg_random, &ctr_drbg);
#else
    r = mbedtls_pk_parse_key(&pk_priv, PrivateKey, sizeof(PrivateKey), NULL, 0);
#endif
  }
  if (0 == r) {
    r = mbedtls_pk_encrypt(&pk, Data, sizeof(Data), Output, &olen, sizeof(Output),
                           mbedtls_ctr_drbg_random, &ctr_drbg);
  } else {
    printf("Failed to load public key\n");
  }

  if (0 == r) {
    printf("ENC:\n");
    for (int i = 0; i < olen; i++) {
      printf("%02X", Output[i]);
    }
    printf("\n\n");
  } else {
    printf("enc failed: r=%d\n", r);
  }

  if (0 == r) {
    r = mbedtls_pk_decrypt(&pk_priv, Output, olen, Output2, &olen2, sizeof(Output2),
                           mbedtls_ctr_drbg_random, &ctr_drbg);
  }
  if (0 == r) {
    printf("DEC:\n");
    for (int i = 0; i < olen2; i++) {
      printf("%02X", Output2[i]);
    }
    printf("\n\n");
  } else {
    printf("dec failed: r=%d\n", r);
  }

  printf("VERIFY GOLDEN that enc with public key:\n");
  if (0 == r) {
    r = mbedtls_pk_decrypt(&pk_priv, EncTxtByPublicKey, sizeof(EncTxtByPublicKey), Output2, &olen2,
                           sizeof(Output2), mbedtls_ctr_drbg_random, &ctr_drbg);
  }
  if (0 == r) {
    printf("DEC GOLDEN with private key:\n");
    for (int i = 0; i < olen2; i++) {
      printf("%02X", Output2[i]);
    }
    printf("\n\n");
  } else {
    printf("dec failed: r=%d\n", r);
  }
#ifdef USE_MBEDTLS_V2
  printf("VERIFY GOLDEN that enc with private key:\n");
  if (0 == r) {
    r = mbedtls_rsa_pkcs1_decrypt(mbedtls_pk_rsa(pk), mbedtls_ctr_drbg_random, &ctr_drbg,
                                  MBEDTLS_RSA_PUBLIC, &olen2, EncTxtByPrivateKey, Output2,
                                  sizeof(Output2));
  }
  if (0 == r) {
    printf("DEC GOLDEN with public key:\n");
    for (int i = 0; i < olen2; i++) {
      printf("%02X", Output2[i]);
    }
    printf("\n\n");
  } else {
    printf("dec failed: r=%d\n", r);
  }
#endif
  mbedtls_ctr_drbg_free(&ctr_drbg);
  mbedtls_pk_free(&pk);
  mbedtls_pk_free(&pk_priv);
  mbedtls_entropy_free(&entropy);

  return r;
}
