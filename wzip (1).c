#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>

typedef struct {
    char *start;
    size_t len;
    unsigned char *data;
    size_t dataSize;
    char first;
    char last;
    int firstCount;
    int lastCount;
    char mergeChar;
    int mergeCount;
} arg_t;


// only for small
static char gLast = '\0';
static int gLastCount = 0;

// for small files since i could not figure out how to make it work
//with the compression so time for the impractical two different methods o_o
// i also did use ai to try to do the same compression stuff but nothing was working
// so i dont think i used anything from those trials but i honestly dont remember
void compressSmall(char *start, size_t len) {
    for (size_t i = 0; i < len; i++) {
        char current = start[i];
        if (gLast == '\0') {
            // First character
            gLast = current;
            gLastCount = 1;
        }
        else if (current == gLast) {
            gLastCount++;
        }
        else {
            fwrite(&gLastCount, sizeof(int), 1, stdout);
            fputc(gLast, stdout);
            gLast = current;
            gLastCount = 1;
        }
    }
}

// split for file chunks
size_t findSplit(char *start, size_t maxLen) {
    if (maxLen <= 1) return maxLen;

    char initial = start[0];
    for (size_t i = 1; i < maxLen; i++) {
        if (start[i] != initial) return i;
    }
    return maxLen;
}

void compress(char *start, size_t len, arg_t *arg) {
    if (len == 0) {
        arg->data = NULL;
        arg->dataSize = 0;
        return;
    }

    unsigned char *buffer = malloc(len);
    size_t bufferIndex = 0;
    char current = start[0];
    int count = 1;

    if (arg->mergeChar != '\0' && current == arg->mergeChar) {
        count += arg->mergeCount;
    }

    // first character run
    arg->first = current;
    arg->firstCount = count;

    for (size_t i = 1; i < len; i++) {
        if (start[i] == current) {
            count++;
        }
        else {
            memcpy(buffer + bufferIndex, &count, sizeof(int));
            buffer[bufferIndex + 4] = current;
            bufferIndex += 5;

            current = start[i];
            count = 1;
        }
    }

    //  last run
    arg->last = current;
    arg->lastCount = count;

    memcpy(buffer + bufferIndex, &count, sizeof(int));
    buffer[bufferIndex + 4] = current;
    bufferIndex += 5;

    arg->data = realloc(buffer, bufferIndex);
    arg->dataSize = bufferIndex;
}

void *worker(void *point) {
    arg_t *arg = (arg_t *)point;
    compress(arg->start, arg->len, arg);
    return NULL;
}

// merge after compressed
void merge(arg_t *chunks, int numChunk, FILE *out) {
    if (numChunk == 0) return;

    unsigned char *final = chunks[0].data;
    size_t finalSize = chunks[0].dataSize;

    for (int i = 1; i < numChunk; i++) {
        if (finalSize > 0 && chunks[i].dataSize > 0 &&
            chunks[i-1].last == chunks[i].first) {

            // merge overlapping runs
            int mergedCount = chunks[i-1].lastCount + chunks[i].firstCount;
            unsigned char *merged = malloc(finalSize + chunks[i].dataSize - 5);

            memcpy(merged, final, finalSize - 5);
            memcpy(merged + finalSize - 5, &mergedCount, sizeof(int));
            merged[finalSize - 1] = chunks[i-1].last;
            memcpy(merged + finalSize, chunks[i].data + 5, chunks[i].dataSize - 5);

            free(final);
            free(chunks[i].data);

            final = merged;
            finalSize += chunks[i].dataSize - 5;
        }
        else {
            // append chunk
            final = realloc(final, finalSize + chunks[i].dataSize);
            memcpy(final + finalSize, chunks[i].data, chunks[i].dataSize);
            finalSize += chunks[i].dataSize;
            free(chunks[i].data);
           // used ai to help me find small errors like where my
           //   memory leaks were
        }
    }
    fwrite(final, 1, finalSize, out);
    free(final);
}

int main(int argc, char *argv[]) {
    if (argc < 2) {
        fprintf(stdout, "wzip: file1 [file2 ...]\n");
         exit(1);
    }

    char last = '\0';
    int lastCount = 0;

    for (int i = 1; i < argc; i++) {
        struct stat st;
        if (stat(argv[i], &st) != 0) {
            perror("stat");
            continue;
        }
        size_t fsize = st.st_size;
        int fd = open(argv[i], O_RDONLY);
        if (fd == -1) {
            perror("open");
            continue;
        }
        char *src = mmap(NULL, fsize, PROT_READ, MAP_PRIVATE, fd, 0);
        if (src == MAP_FAILED) {
            perror("mmap");
            close(fd);
            continue;
        }

        // large -> 3 threads -> merge
        if (fsize > 4096) {
            pthread_t threads[3];
            arg_t args[3];
            size_t split1 = findSplit(src, fsize/3);
            size_t split2 = findSplit(src + split1, fsize/3) + split1;

            args[0] = (arg_t){.start = src, .len = split1};
            args[1] = (arg_t){.start = src + split1, .len = split2 - split1};
            args[2] = (arg_t){.start = src + split2, .len = fsize - split2};

            for (int t = 0; t < 3; t++) {
                pthread_create(&threads[t], NULL, worker, &args[t]);
            }
            for (int t = 0; t < 3; t++) {
                pthread_join(threads[t], NULL);
            }

            merge(args, 3, stdout);
        }
        else {
            compressSmall(src, fsize);
        }

        munmap(src, fsize);
        // ai to help with memory leaks
        //   if you can't tell, i couldn't tell which
        //   part was giving me errors o_o
        close(fd);
    }

    if (gLastCount > 0) {
        fwrite(&gLastCount, sizeof(int), 1, stdout);
        fputc(gLast, stdout);
    }
    return 0;
}

