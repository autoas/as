#include <stdio.h>
#include <stdint.h>
#include <vector>

#include "crypto.h"

#include <string.h>

const uint8_t Data[] = {0x17, 0x0C, 0x1F, 0x01, 0x08, 0x32, 0x02, 0x01, 0x01, 0x97, 0};
uint8_t DecOutput[1024 * 1024];
uint8_t EncOutput[1024 * 1024];

void dump(const char *prefix, const uint8_t *data, uint32_t len) {
  printf("%s:\n", prefix);
  for (uint32_t i = 0; i < len; i++) {
    printf("%02X", data[i]);
  }
  printf("\n");
}

int main(int argc, char *argv[]) {
  const int bitsize = 1024;
  std::vector<uint8_t> public_key;
  public_key.resize(bitsize * 5 / 8);
  uint32_t public_key_len = public_key.size();

  std::vector<uint8_t> private_key;
  private_key.resize(bitsize * 5 / 8);
  uint32_t private_key_len = private_key.size();

  auto r = crypto_rsa_keygen(bitsize, public_key.data(), &public_key_len, private_key.data(),
                             &private_key_len);
  if (r != 0) {
    printf("keygen failed: %d\n", r);
  } else {
    uint32_t encoutlen = sizeof(EncOutput);
    uint32_t decoutlen = sizeof(DecOutput);
    dump("data", Data, sizeof(Data));
    r = crypto_rsa_encrypt(Data, sizeof(Data), EncOutput, &encoutlen, public_key.data(),
                           public_key_len);
    if (r != 0) {
      printf("enc with public key failed: %d\n", r);
    } else {
      dump("enc ", EncOutput, encoutlen);
      r = crypto_rsa_decrypt(EncOutput, encoutlen, DecOutput, &decoutlen, private_key.data(),
                             private_key_len);
      if (r != 0) {
        printf("dec with private key failed: %d\n", r);
      } else {
        dump("dec ", DecOutput, decoutlen);
      }
    }
  }

  if (0 == r) {
    uint32_t encoutlen = sizeof(EncOutput);
    uint32_t decoutlen = sizeof(DecOutput);
    printf("\n REVERSE:\n");
    dump("data", Data, sizeof(Data));
    r = crypto_rsa_encrypt(Data, sizeof(Data), EncOutput, &encoutlen, private_key.data(),
                           private_key_len | CRYPTO_RSA_REVERSE);
    if (r != 0) {
      printf("enc with private key failed: %d\n", r);
    } else {
      dump("enc ", EncOutput, encoutlen);
      r = crypto_rsa_decrypt(EncOutput, encoutlen, DecOutput, &decoutlen, public_key.data(),
                             public_key_len | CRYPTO_RSA_REVERSE);
      if (r != 0) {
        printf("dec with public key failed: %d\n", r);
      } else {
        dump("dec ", DecOutput, decoutlen);
      }
    }
  }

  return r;
}
