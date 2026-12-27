#include <stddef.h>

size_t parse_number(char *str) {
   size_t result = 0;
   if (!str) {
      return 0;
   }// if
   if (str[0] == '0' && (str[1] == 'x' || str[1] == 'X')) {
      str += 2;
      while (*str) {
         size_t digit;
         if (*str >= '0' && *str <= '9') {
            digit = (size_t)(*str - '0');
         } else if (*str >= 'a' && *str <= 'f') {
            digit = (size_t)(*str - 'a' + 10);
         } else if (*str >= 'A' && *str <= 'F') {
            digit = (size_t)(*str - 'A' + 10);
         } else {
            break;
         }// if
         result = result * 16 + digit;
         str++;
      }// while
   } else {
      while (*str >= '0' && *str <= '9') {
         result = result * 10 + (*str - '0');
         str++;
      }
   }
   return result;
}// parse_number
