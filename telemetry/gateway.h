#ifndef DECK_GATEWAY_H
#define DECK_GATEWAY_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Parse the user-supplied ENET link-local address, in host byte order.
 * The first and last /24 of the link-local /16 are reserved by RFC 3927. */
static uint32_t deck_gateway_address(const char *s, size_t len) {
    const char prefix[] = "169.254.";
    if (len && s[len - 1] == '\n') {
        --len;
        if (len && s[len - 1] == '\r') --len;
    }
    if (len <= sizeof prefix - 1 || memcmp(s, prefix, sizeof prefix - 1)) return 0;
    size_t pos = sizeof prefix - 1;
    uint32_t address = 0xa9fe;
    for (unsigned i = 0; i < 2; ++i) {
        size_t start = pos;
        unsigned octet = 0;
        while (pos < len && s[pos] >= '0' && s[pos] <= '9') {
            if (pos - start >= 3) return 0;
            octet = octet * 10 + (unsigned)(s[pos++] - '0');
        }
        if (pos == start || octet > 255 || (pos - start > 1 && s[start] == '0')) return 0;
        address = (address << 8) | octet;
        if (i == 0 && (octet == 0 || octet == 255 || pos == len || s[pos++] != '.')) return 0;
    }
    return pos == len ? address : 0;
}

static uint32_t deck_read_gateway(const char *files_dir) {
    if (!files_dir || !*files_dir) return 0;
    char path[512];
    int size = snprintf(path, sizeof path, "%s/gateway-ip.txt", files_dir);
    if (size < 0 || (size_t)size >= sizeof path) return 0;
    FILE *file = fopen(path, "rb");
    if (!file) return 0;
    char text[18]; /* longest IPv4 address + CRLF + one byte to detect overflow */
    size_t n = fread(text, 1, sizeof text, file);
    uint32_t address = !ferror(file) && n < sizeof text ? deck_gateway_address(text, n) : 0;
    fclose(file);
    return address;
}

#endif
