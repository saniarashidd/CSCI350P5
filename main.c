//to compile gcc -O2 main.c -o main
//to run ./main <input.txt >output.txt
#include <ctype.h>
#include <search.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// for pipe(), fork(), read(), write(), close(), and wait()
#include <sys/wait.h>
#include <unistd.h>

#define MAX_UNIQUES 60000
#define N 8 // number of mappers (from slides)
#define M 2 // number of reducers (from slides)

static int masterToMappers[N][2]; //master writes words, mapper reads
static int mappersToReducers[N][M][2]; // mapper writes to key-val pairs, reducer reads
static int reducersToMaster[M][2]; // reducer writes results, master reads

typedef struct {
    char* word;
    int count;
} count;

// Comparison function for qsort() ordering by count descending.
int cmp_count(const void* p1, const void* p2) {
    int c1 = ((count*)p1)->count;
    int c2 = ((count*)p2)->count;
    if (c1 == c2) return 0;
    if (c1 < c2) return 1;
    return -1;
}


/*
Sania Rashid
- Read data from main
- Add word to word count list and keep track of how many occurrences
- Write word-wordCount kv pair to reducer depending on what letter 
the word starts with
*/
void mapper(int pipe) {
    char word[101], letter[1];
    int status, w_status;
    int currIdx;

    //allocate array to store words and counts
    //from slides
    count* words = calloc(MAX_UNIQUES, sizeof(count));
    int num_words = 0;

    // Allocate hash table.
    if (hcreate(MAX_UNIQUES) == 0) {
        fprintf(stderr, "error creating hash table\n");
        exit(1);
    }
    //read a char at a time from the master pipe
    //read() will return 0 when there is no more input
    while ((status = read(masterToMappers[pipe][0], letter, 1)) > 0) {
        currIdx = 0;

        //read chars until null terminator
        //master sends each word as a null-terminator
        while (*letter != '\0') {
            word[currIdx++] = *letter;
            status = read(masterToMappers[pipe][0], letter, 1);
        }
        word[currIdx] = '\0'; //null terminate
        //do something with word
        //add to hash table with count

        //search for word in hash table
        ENTRY item = {word, NULL};
        ENTRY *found = hsearch(item, FIND);
        if (found != NULL) {
            //word exists, increment count
            (*(int*)found-> data)++;
        } else {
            //else add new entry
            item.key = strdup(word);
            int *nptr = malloc(sizeof(int));
            *nptr = 1;
            item.data = nptr;
            hsearch(item, ENTER);
            words[num_words++].word = item.key;
        }
    }

    //write word count pair to reducer
    for (int i = 0; i < num_words; i++) {
        //look up count from hash table
        ENTRY item = {words[i].word, NULL};
        ENTRY *found = hsearch(item, FIND);
        words[i].count = *(int*)found->data;

        //a-m is 0, n-z is 1
        int r = (words[i].word[0] >= 'n') ? 1 : 0; //splits alphabet
        //write word and count tot he reducer's pipe
        dprintf(mappersToReducers[pipe][r][1], "%s %d\n", words[i].word, words[i].count);

    }
    free(words);
    exit(0);
}

//sort alaphabetically
int alphabet_sort(const void* p1, const void* p2) {
    return strcmp(((count*)p1)->word, ((count*)p2)->word);
}

/*
Sania Rashid
- Read the word-wordCount kv pair
- Sort the word
- Write resulting list to master
*/
void reducer(int pipe) {
    char word[101];
    int w_status, cnt;

    //allocate array to store words and counts
    //from slides
    count* words = calloc(MAX_UNIQUES, sizeof(count));
    int num_words = 0;

    // Allocate hash table.
    if (hcreate(MAX_UNIQUES) == 0) {
        fprintf(stderr, "error creating hash table\n");
        exit(1);
    }

    //read word count pairs from all 8 mappers
    for (int i = 0; i < N; i++) {
        FILE *in = fdopen(mappersToReducers[i][pipe][0], "r");
        while (fscanf(in, "%100s %d", word, &cnt) == 2) {
            ENTRY item = {word, NULL};
            ENTRY *found = hsearch(item, FIND);
            if (found != NULL) {
                //word seen from other mapper, add to cnt
                (*(int*)found-> data) += cnt;
            } else {
                //else add new word
                item.key = strdup(word);
                int *nptr = malloc(sizeof(int));
                *nptr = cnt;
                item.data = nptr;
                hsearch(item, ENTER);
                words[num_words++].word = item.key;
            }
        }
        fclose(in);
    }

    //fill counts
    for (int i = 0; i < num_words; i++) {
        ENTRY item = {words[i].word, NULL};
        ENTRY *found = hsearch(item, FIND);
        words[i].count = *(int*)found -> data;
    }

    //sort alphabetically
    qsort(words, num_words, sizeof(count), alphabet_sort);

    //write to master
    for (int i = 0; i < num_words; i++) {
        //write word as null terminated string (from slides)
        w_status = write(reducersToMaster[pipe][1], words[i].word, strlen(words[i].word)+1);
        //write count as int
        w_status = write(reducersToMaster[pipe][1], &words[i].count, sizeof(words[i].count));
    }
    free(words);
    exit(0);
 }




int main() {
    // The hcreate hash table doesn't provide a way to iterate, so
    // store the words in an array too (also used for sorting).

    // Create pipes for communication between master, mappers, and reducers and check for errors on every pipe() call - Neta Shubin 
    for (int i = 0; i < N; i++) {
        if (pipe(masterToMappers[i]) < 0) {
            printf("Error in creating pipes\n");
            return 1;
        }
        for (int j = 0; j < M; j++) {
            if (pipe(mappersToReducers[i][j]) < 0) {
                printf("Error in creating pipes\n");
                return 1;
            }
        }
    }

    for (int j = 0; j < M; j++) {
        if (pipe(reducersToMaster[j]) < 0) {
            printf("Error in creating pipes\n");
            return 1;
        }
    }

    // Do fork N mappers + M reducers
    // Fork N mappers
    for (int i = 0; i < N; i++) {
        pid_t pid = fork();
        if (pid < 0) {
            printf("Error forking mapper\n");
            return 1;
        }
        // If child process, close unused pipe ends and call mapper
        if (pid == 0) {
            // Mapper i reads from masterToMappers[i][0] and writes to mappersToReducers[i][0..M-1][1].
            for (int m = 0; m < N; m++) {
                if (m != i) {
                    close(masterToMappers[m][0]); // Close read end of other mappers
                }
                close(masterToMappers[m][1]); // Close write end of all mappers

                for (int r = 0; r < M; r++) {
                    close(mappersToReducers[m][r][0]); // Close read end of all mappers to reducers
                    if (m != i) {
                        close(mappersToReducers[m][r][1]); // Close write end of other mappers to reducers
                    }
                }
            }
            // Close unused ends of reducersToMaster pipes
            for (int r = 0; r < M; r++) {
                close(reducersToMaster[r][0]);
                close(reducersToMaster[r][1]);
            }

            // Call the mapper function for this child process
            mapper(i);
            exit(0);
        }
    }

    // Fork M reducers
    for (int j = 0; j < M; j++) {
        pid_t pid = fork();
        if (pid < 0) {
            printf("Error forking reducer\n");
            return 1;
        }
        // If child process, close unused pipe ends and call reducer
        if (pid == 0) {
            // Reducer j reads from mappersToReducers[0..N-1][j][0] and writes to reducersToMaster[j][1].
            for (int m = 0; m < N; m++) {
                // Close unused ends of masterToMappers pipes
                close(masterToMappers[m][0]);
                close(masterToMappers[m][1]);

                for (int r = 0; r < M; r++) {
                    if (r != j) {
                        close(mappersToReducers[m][r][0]); // Close read end of other reducers
                    }
                    close(mappersToReducers[m][r][1]); // Close write end of all mappers to reducers
                }
            }
            // Close unused ends of reducersToMaster pipes
            for (int r = 0; r < M; r++) {
                close(reducersToMaster[r][0]); // Close read end of all reducers to master
                if (r != j) {
                    close(reducersToMaster[r][1]); // Close write end of other reducers to master
                }
            }

            // Call the reducer function for this child process
            reducer(j);
            exit(0);
        }
    }

    for (int i = 0; i < N; i++) {
        close(masterToMappers[i][0]);
        for (int j = 0; j < M; j++) {
            close(mappersToReducers[i][j][0]);
            close(mappersToReducers[i][j][1]);
        }
    }
    for (int j = 0; j < M; j++) {
        close(reducersToMaster[j][1]);
    }

    // INPUT SPLITTING - Sania Rashid (full logic) + Neta Shubin (for cleaning input words aka lowercase/punctuation removal)
    // Read input file, split words into N chunks, send to mappers
    int chunk = 0;
    char word[101];
    while (scanf("%100s", word) == 1) {
        char cleaned[101];
        int c_idx = 0;

        for (unsigned char *p = (unsigned char *)word; *p; p++) {
            if (isalnum(*p)) {
                cleaned[c_idx++] = (char)tolower(*p);
            }
        }
        cleaned[c_idx] = '\0';

        // Skip tokens that became empty 
        if (c_idx == 0) {
            continue;
        }

        size_t len_with_null = strlen(cleaned) + 1;
        if (write(masterToMappers[chunk % N][1], cleaned, len_with_null) < 0) {
            perror("write to mapper");
            return 1;
        }
        chunk++;
    }
    // Signal EOF to all mappers
    for (int i = 0; i < N; i++) close(masterToMappers[i][1]);

    // Wait for reducer to send back the resulting word-wordCount - Neta Shubin
    count *words = calloc(MAX_UNIQUES, sizeof(count));
    if (words == NULL) {
        fprintf(stderr, "out of memory in calloc\n");
        return 1;
    }
    int num_words = 0; // Use as index in words array

    // Read from reducersToMaster pipes
    for (int j = 0; j < M; j++) {
        int fd = reducersToMaster[j][0];
        while (1) {
            char buf[101];
            int idx = 0;
            ssize_t r;

            // Read null-terminated word
            while ((r = read(fd, &buf[idx], 1)) > 0) {
                if (buf[idx] == '\0') {
                    break;
                }
                if (idx < 100) {
                    idx++;
                }
            }
            buf[idx] = '\0';

            // If no bytes were read at start of next record, reducer reached EOF
            if (r <= 0 && idx == 0) {
                break;
            }

            // Read count as int
            int cnt = 0;
            ssize_t c_bytes = read(fd, &cnt, sizeof(cnt));
            if (c_bytes != (ssize_t)sizeof(cnt)) {
                fprintf(stderr, "incomplete count read from reducer %d\n", j);
                break;
            }

            if (num_words >= MAX_UNIQUES) {
                fprintf(stderr, "exceeded MAX_UNIQUES\n");
                return 1;
            }

            // Store the word and count in the words array
            words[num_words].word = strdup(buf); // Store word
            if (words[num_words].word == NULL) {
                fprintf(stderr, "out of memory in strdup\n");
                return 1;
            }
            words[num_words].count = cnt; // Store count
            num_words++;
        }
        close(fd);
    }

    // Reap all N + M child processes
    for (int k = 0; k < N + M; k++) {
        if (wait(NULL) < 0) {
            perror("wait");
        }
    }

    // Sort results 
    qsort(words, num_words, sizeof(count), alphabet_sort);

    for (int i = 0; i < num_words; i++) {
        printf("%s %d\n", words[i].word, words[i].count);
        free(words[i].word);
    }
    free(words);

    return 0;
    

    // count* words = calloc(MAX_UNIQUES, sizeof(count));
    // int num_words = 0;

    // // Allocate hash table.
    // if (hcreate(MAX_UNIQUES) == 0) {
    //     fprintf(stderr, "error creating hash table\n");
    //     return 1;
    // }

    // char word[101]; // 100-char word plus NUL byte
    // while (scanf("%100s", word) != EOF) {
    //     // Convert word to lower case in place.
    //     for (char* p = word; *p; p++) {
    //         *p = tolower(*p);
    //     }

    //     // Search for word in hash table.
    //     ENTRY item = {word, NULL};
    //     ENTRY* found = hsearch(item, FIND);
    //     if (found != NULL) {
    //         // Word already in table, increment count.
    //         int* nptr = (int*)found->data;
    //         (*nptr)++;
    //     } else {
    //         // Word not in table, insert it with count 1.
    //         item.key = strdup(word); // need to copy word
    //         if (item.key == NULL) {
    //             fprintf(stderr, "out of memory in strdup\n");
    //             return 1;
    //         }
    //         int* nptr = malloc(sizeof(int));
    //         if (nptr == NULL) {
    //             fprintf(stderr, "out of memory in malloc\n");
    //             return 1;
    //         }
    //         *nptr = 1;
    //         item.data = nptr;
    //         ENTRY* entered = hsearch(item, ENTER);
    //         if (entered == NULL) {
    //             fprintf(stderr, "table full, increase MAX_UNIQUES\n");
    //             return 1;
    //         }

    //         // And add to words list for iterating.
    //         words[num_words].word = item.key;
    //         num_words++;
    //     }
    // }

    // // Iterate once to add counts to words list, then sort.
    // for (int i = 0; i < num_words; i++) {
    //     ENTRY item = {words[i].word, NULL};
    //     ENTRY* found = hsearch(item, FIND);
    //     if (found == NULL) { // shouldn't happen
    //         fprintf(stderr, "key not found: %s\n", item.key);
    //         return 1;
    //     }
    //     words[i].count = *(int*)found->data;
    // }
    // qsort(&words[0], num_words, sizeof(count), cmp_count); 

    // // Iterate again to print output.
    // for (int i = 0; i < num_words; i++) {
    //     printf("%s %d\n", words[i].word, words[i].count);
    // }

    // return 0;
}
