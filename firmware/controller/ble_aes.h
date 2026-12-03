/* AES-128 encryption (FIPS-197) and the Bluetooth security functions built on it: e, c1 and s1 of LE legacy
 * pairing (Core Specification Vol 3 Part H 2.2). Controller mode pairs with a controller that asks for it
 * (media_ble_central.inc). Bluetooth values are least significant octet first, as on air; AES itself takes the
 * most significant octet first, so ble_e reverses around it. No tables beyond the S-box: small and fast enough
 * for a pairing (six blocks) and each encryption start (one). */
#ifndef FROST_BLE_AES_H
#define FROST_BLE_AES_H
#include <stdint.h>

static const uint8_t ble_aes_sbox[256] = {
    0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,
    0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
    0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,
    0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
    0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,
    0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
    0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,
    0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
    0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,
    0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
    0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16};

static uint8_t ble_aes_xt(uint8_t x){return (uint8_t)((x<<1)^((x&0x80u)?0x1bu:0u));}

/* out = AES-128(key, in), FIPS-197 octet order; out may be in */
static void ble_aes128(const uint8_t key[16],const uint8_t in[16],uint8_t out[16])
{
    uint8_t s[16],k[16],t[4],rc=1;unsigned i,r;
    for(i=0;i<16u;i++){s[i]=(uint8_t)(in[i]^key[i]);k[i]=key[i];}
    for(r=1;r<=10u;r++){
        /* the next round key */
        t[0]=(uint8_t)(ble_aes_sbox[k[13]]^rc);t[1]=ble_aes_sbox[k[14]];t[2]=ble_aes_sbox[k[15]];t[3]=ble_aes_sbox[k[12]];
        for(i=0;i<16u;i++)k[i]=(uint8_t)(k[i]^(i<4u?t[i]:k[i-4u]));
        rc=ble_aes_xt(rc);
        /* SubBytes, ShiftRows */
        for(i=0;i<16u;i++)s[i]=ble_aes_sbox[s[i]];
        {uint8_t u=s[1];s[1]=s[5];s[5]=s[9];s[9]=s[13];s[13]=u;
         u=s[2];s[2]=s[10];s[10]=u;u=s[6];s[6]=s[14];s[14]=u;
         u=s[15];s[15]=s[11];s[11]=s[7];s[7]=s[3];s[3]=u;}
        /* MixColumns (not in the last round), AddRoundKey */
        if(r<10u)for(i=0;i<16u;i+=4u){
            uint8_t a=s[i],b=s[i+1u],c=s[i+2u],d=s[i+3u],e=(uint8_t)(a^b^c^d);
            s[i]=(uint8_t)(a^e^ble_aes_xt((uint8_t)(a^b)));s[i+1u]=(uint8_t)(b^e^ble_aes_xt((uint8_t)(b^c)));
            s[i+2u]=(uint8_t)(c^e^ble_aes_xt((uint8_t)(c^d)));s[i+3u]=(uint8_t)(d^e^ble_aes_xt((uint8_t)(d^a)));
        }
        for(i=0;i<16u;i++)s[i]^=k[i];
    }
    for(i=0;i<16u;i++)out[i]=s[i];
}

/* the security function e: Bluetooth octet order (least significant first) in and out */
static void ble_e(const uint8_t key[16],const uint8_t in[16],uint8_t out[16])
{
    uint8_t k[16],p[16];unsigned i;
    for(i=0;i<16u;i++){k[i]=key[15u-i];p[i]=in[15u-i];}
    ble_aes128(k,p,p);
    for(i=0;i<16u;i++)out[i]=p[15u-i];
}

/* c1: the confirm value. preq and pres are the 7-octet pairing request and response as sent, opcode first;
 * ia/ra the initiator's and responder's addresses, iat/rat their types (1 random) */
static void ble_c1(const uint8_t k[16],const uint8_t r[16],const uint8_t preq[7],const uint8_t pres[7],
                   unsigned iat,const uint8_t ia[6],unsigned rat,const uint8_t ra[6],uint8_t out[16])
{
    uint8_t p[16];unsigned i;
    p[0]=(uint8_t)iat;p[1]=(uint8_t)rat;
    for(i=0;i<7u;i++){p[2u+i]=preq[i];p[9u+i]=pres[i];}
    for(i=0;i<16u;i++)p[i]^=r[i];
    ble_e(k,p,out);
    for(i=0;i<6u;i++){p[i]=ra[i];p[6u+i]=ia[i];}
    for(i=12;i<16u;i++)p[i]=0;
    for(i=0;i<16u;i++)p[i]^=out[i];
    ble_e(k,p,out);
}

/* s1: the short-term key from the responder's (r1) and initiator's (r2) random values */
static void ble_s1(const uint8_t k[16],const uint8_t r1[16],const uint8_t r2[16],uint8_t out[16])
{
    uint8_t p[16];unsigned i;
    for(i=0;i<8u;i++){p[i]=r2[i];p[8u+i]=r1[i];}
    ble_e(k,p,out);
}

/* AES-CCM of an LE data PDU (Core Vol 6 Part E): sk is the session key in Bluetooth order (least significant
 * octet first), counter the 39-bit packet counter, dir 1 for central to peripheral, iv the 8 octets IVm then IVs,
 * hdr the PDU's first header octet (NESN, SN and MD are masked here). Encrypts d[0..n) in place and writes the
 * 4-octet MIC to mic; or, with decrypt, decrypts in place and returns 1 when mic matched. n is at most 27. */
static int ble_ccm(const uint8_t sk[16],uint32_t counter,unsigned dir,const uint8_t iv[8],uint8_t hdr,
                   uint8_t *d,unsigned n,uint8_t mic[4],int decrypt)
{
    uint8_t k[16],a[16],x[16],s[16],nonce[13];unsigned i,j,blk;
    for(i=0;i<16u;i++)k[i]=sk[15u-i];
    nonce[0]=(uint8_t)counter;nonce[1]=(uint8_t)(counter>>8);nonce[2]=(uint8_t)(counter>>16);nonce[3]=(uint8_t)(counter>>24);
    nonce[4]=(uint8_t)(dir?0x80u:0u);
    for(i=0;i<8u;i++)nonce[5u+i]=iv[i];
    /* CBC-MAC over B0, the header (the associated data) and the plaintext */
    x[0]=0x49;for(i=0;i<13u;i++)x[1u+i]=nonce[i];x[14]=0;x[15]=(uint8_t)n;
    ble_aes128(k,x,x);
    for(i=0;i<16u;i++)a[i]=0;a[0]=0;a[1]=1;a[2]=(uint8_t)(hdr&0xE3u);
    for(i=0;i<16u;i++)x[i]^=a[i];
    ble_aes128(k,x,x);
    a[0]=0x01;for(i=0;i<13u;i++)a[1u+i]=nonce[i];
    if(decrypt)for(blk=0,j=0;j<n;blk++){           /* decrypt first, then authenticate the plaintext */
        a[14]=0;a[15]=(uint8_t)(blk+1u);ble_aes128(k,a,s);
        for(i=0;i<16u && j<n;i++,j++)d[j]^=s[i];
    }
    for(j=0;j<n;){
        for(i=0;i<16u && j<n;i++,j++)x[i]^=d[j];
        ble_aes128(k,x,x);
    }
    if(!decrypt)for(blk=0,j=0;j<n;blk++){
        a[14]=0;a[15]=(uint8_t)(blk+1u);ble_aes128(k,a,s);
        for(i=0;i<16u && j<n;i++,j++)d[j]^=s[i];
    }
    a[14]=0;a[15]=0;ble_aes128(k,a,s);
    if(decrypt){for(i=0;i<4u;i++)if(mic[i]!=(uint8_t)(x[i]^s[i]))return 0;return 1;}
    for(i=0;i<4u;i++)mic[i]=(uint8_t)(x[i]^s[i]);
    return 1;
}
#endif
