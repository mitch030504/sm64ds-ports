/* Standalone fixed-point loads, transforms, clipping and depth tests. */
unsigned tune_probe(unsigned seed)
{
    unsigned ram[16384], sum = 0;
    for (unsigned i = 0; i < 16384; ++i) ram[i] = seed = seed * 1664525u + 1013904223u;
    for (unsigned i = 0; i < 8000000; ++i) {
        unsigned p = ram[(i + (sum >> 20)) & 16383];
        float x = (int)(p & 65535) - 32768, y = (int)(p >> 16) - 32768;
        float z = 1 + (ram[(i + 1) & 16383] & 65535);
        int u = (int)((x * .875f + y * .375f) * 256 / z);
        unsigned j = (unsigned)(u + 256) & 16383;
        if (j < 512 && z < (ram[j] & 65535)) ram[j] = p ^ i;
        sum = (sum << 5) ^ (sum >> 27) ^ ram[j] ^ (unsigned)u;
    }
    return sum;
}
