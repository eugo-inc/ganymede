/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for libgcrypt: rsa pkcs1; calls gcry_sexp_build(), gcry_pk_encrypt(), gcry_sexp_release(), gcry_sexp_find_token().
 */

#include <gcrypt.h>
#include <assert.h>
#include <string.h>
#include <stdio.h>

#define KEY_BITS 2048
#define LONGEST ((size_t)KEY_BITS / 8 - 11)

/* Encrypts `message` to the public key and decrypts it again; 0 when the same bytes come back. */
static gcry_error_t round_trip(gcry_sexp_t key, const unsigned char *message, size_t length) {
    gcry_sexp_t data = NULL, cipher = NULL, plain = NULL, value;
    gcry_error_t err = gcry_sexp_build(&data, NULL, "(data (flags pkcs1) (value %b))", (int)length, message);
    assert(err == 0);
    err = gcry_pk_encrypt(&cipher, data, key);
    gcry_sexp_release(data);
    if (err) {
        return err;
    }
    /* The flag tells the decryption to take the padding off. */
    value = gcry_sexp_find_token(cipher, "a", 0);
    assert(value != NULL);
    gcry_sexp_t boxed = NULL;
    err = gcry_sexp_build(&boxed, NULL, "(enc-val (flags pkcs1) (rsa %S))", value);
    assert(err == 0);
    gcry_sexp_release(value);
    gcry_sexp_release(cipher);
    err = gcry_pk_decrypt(&plain, boxed, key);
    gcry_sexp_release(boxed);
    if (err) {
        return err;
    }
    value = gcry_sexp_find_token(plain, "value", 0);
    size_t got = 0;
    const char *bytes = gcry_sexp_nth_data(value ? value : plain, value ? 1 : 0, &got);
    assert(bytes != NULL && got == length && memcmp(bytes, message, length) == 0);
    gcry_sexp_release(value);
    gcry_sexp_release(plain);
    return 0;
}

int main(void) {
    assert(gcry_check_version(NULL) != NULL);
    gcry_control(GCRYCTL_ENABLE_QUICK_RANDOM, 0);
    gcry_control(GCRYCTL_DISABLE_SECMEM, 0);
    gcry_control(GCRYCTL_INITIALIZATION_FINISHED, 0);

    gcry_sexp_t parameters = NULL, key = NULL;
    gcry_error_t err = gcry_sexp_build(&parameters, NULL, "(genkey (rsa (nbits %d) (transient-key)))", KEY_BITS);
    assert(err == 0);
    err = gcry_pk_genkey(&key, parameters);
    assert(err == 0);

    unsigned char message[LONGEST + 1];
    memset(message, 0x5a, sizeof(message));
    err = round_trip(key, message, LONGEST);
    assert(err == 0);

    message[0] = 0x00;
    err = round_trip(key, message, LONGEST);
    if (err) {
        fprintf(stderr, "a right message of %zu bytes that begins with a zero byte was refused: %s\n", LONGEST,
                gcry_strerror(err));
        return 1;
    }
    assert(round_trip(key, message, 16) == 0);
    assert(round_trip(key, message, LONGEST + 1) != 0);

    gcry_sexp_release(key);
    gcry_sexp_release(parameters);
    printf("libgcrypt %s: RSA with PKCS#1 v1.5 padding gives back every message\n", gcry_check_version(NULL));
    return 0;
}
