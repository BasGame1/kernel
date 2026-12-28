#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

/* Special SOS update package creator with NamedKey ('00'-separated 4-field key) */
#define SOS_MAGIC 0x534F535F4B455931ULL
#define SOS_OPT_REPLACE_KEY     1
#define SOS_OPT_ROLLBACK        2
#define SOS_OPT_DISABLE_UPDATES 3
#define SOS_OPT_KILLSWITCH      4

struct sos_header {
   uint64_t magic;
   uint8_t option;
   uint8_t reserved[3];
   uint32_t named_key_len;
   uint32_t new_key_len;
   uint64_t mac;
};

static uint64_t fnv1a_hash(const uint8_t *data, size_t len, uint64_t seed) {
   uint64_t h = 14695981039346656037ULL ^ seed;
   for (size_t i = 0; i < len; i++) {
      h = (h ^ data[i]) * 1099511628211ULL;
   }// for
   return h;
}// fnv1a_hash

static void read_urandom(uint8_t *buf, size_t len) {
   FILE *f = fopen("/dev/urandom", "rb");
   if (!f) {
      perror("fopen /dev/urandom");
      exit(1);
   }// if
   if (fread(buf, 1, len, f) != len) {
      fclose(f);
      fprintf(stderr, "short read from /dev/urandom\n");
      exit(1);
   }// if
   fclose(f);
}// read_urandom

static void to_hex(const uint8_t *in, size_t len, char *out) {
   static const char hex[] = "0123456789abcdef";
   for (size_t i = 0; i < len; i++) {
      out[i * 2] = hex[(in[i] >> 4) & 0xF];
      out[i * 2 + 1] = hex[in[i] & 0xF];
   }// for
   out[len * 2] = '\0';
}// to_hex

int main(int argc, char **argv) {
   if (argc < 6) {
      fprintf(stderr, "Usage: %s <key_path> <author> <computer> <replace|rollback|disable|killswitch> <output_pkg> [new_key_path]\n", argv[0]);
      return 1;
   }// if

   const char *key_path = argv[1];
   const char *author = argv[2];
   const char *computer = argv[3];
   const char *opt_str = argv[4];
   const char *out_path = argv[5];

   uint8_t opt = 0;
   if (strcmp(opt_str, "replace") == 0) {
      opt = SOS_OPT_REPLACE_KEY;
   } else if (strcmp(opt_str, "rollback") == 0) {
      opt = SOS_OPT_ROLLBACK;
   } else if (strcmp(opt_str, "disable") == 0) {
      opt = SOS_OPT_DISABLE_UPDATES;
   } else if (strcmp(opt_str, "killswitch") == 0) {
      opt = SOS_OPT_KILLSWITCH;
   } else {
      fprintf(stderr, "Unknown option: %s\n", opt_str);
      return 1;
   }// if

   FILE *kf = fopen(key_path, "rb");
   if (!kf) {
      perror("fopen key_path");
      return 1;
   }// if
   uint8_t key_buf[256] = {0};
   size_t key_len = fread(key_buf, 1, sizeof(key_buf), kf);
   fclose(kf);
   if (key_len == 0) {
      fprintf(stderr, "Empty key file\n");
      return 1;
   }// if

   uint8_t new_key_buf[256] = {0};
   size_t new_key_len = 0;
   if (opt == SOS_OPT_REPLACE_KEY) {
      if (argc < 7) {
         fprintf(stderr, "replace option requires <new_key_path>\n");
         return 1;
      }// if
      FILE *nf = fopen(argv[6], "rb");
      if (!nf) {
         perror("fopen new_key_path");
         return 1;
      }// if
      new_key_len = fread(new_key_buf, 1, sizeof(new_key_buf), nf);
      fclose(nf);
      if (new_key_len == 0) {
         fprintf(stderr, "Empty new key file\n");
         return 1;
      }// if
   }// if

   /* Build NamedKey: author_hash '00' computer_hash '00' unique_id '00' key_hash */
   uint64_t author_h = fnv1a_hash((const uint8_t *)author, strlen(author), 0xA1A2A3A4ULL);
   uint64_t comp_h = fnv1a_hash((const uint8_t *)computer, strlen(computer), 0xC1C2C3C4ULL);
   uint64_t key_h = fnv1a_hash(key_buf, key_len, 0xD1D2D3D4ULL);
   uint8_t uid_raw[8];
   read_urandom(uid_raw, sizeof(uid_raw));
   char uid_hex[17];
   to_hex(uid_raw, sizeof(uid_raw), uid_hex);

   char named_key[256];
   int nk_len = snprintf(named_key, sizeof(named_key), "%016llx00%016llx00%s00%016llx",
                         (unsigned long long)author_h,
                         (unsigned long long)comp_h,
                         uid_hex,
                         (unsigned long long)key_h);
   if (nk_len <= 0 || (size_t)nk_len >= sizeof(named_key)) {
      fprintf(stderr, "NamedKey formatting failed\n");
      return 1;
   }// if

   struct sos_header hdr;
   memset(&hdr, 0, sizeof(hdr));
   hdr.magic = SOS_MAGIC;
   hdr.option = opt;
   hdr.named_key_len = (uint32_t)nk_len;
   hdr.new_key_len = (uint32_t)new_key_len;
   uint64_t mac = fnv1a_hash((const uint8_t *)named_key, (size_t)nk_len, key_h);
   mac = fnv1a_hash(new_key_buf, new_key_len, mac ^ (uint64_t)opt);
   hdr.mac = mac;

   FILE *out = fopen(out_path, "wb");
   if (!out) {
      perror("fopen output_pkg");
      return 1;
   }// if
   fwrite(&hdr, sizeof(hdr), 1, out);
   fwrite(named_key, 1, (size_t)nk_len, out);
   if (new_key_len > 0) {
      fwrite(new_key_buf, 1, new_key_len, out);
   }// if
   fclose(out);

   printf("generated SOS package %s (opt=%u, named_key_len=%d, new_key_len=%zu)\n",
          out_path, opt, nk_len, new_key_len);
   return 0;
}// main
