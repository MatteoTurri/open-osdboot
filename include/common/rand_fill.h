#ifndef RAND_FILL_H
#define RAND_FILL_H

/* overwrites a buffer with random bytes, from the RAND_BYTE of the includer */
#define RAND_FILL(buf, n) \
    { \
        int i_; \
        u_char *p_ = (u_char *)(buf); \
        for (i_ = 0; i_ < (n); i_++) \
            p_[i_] = RAND_BYTE(); \
    }

#endif /* RAND_FILL_H */
