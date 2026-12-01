//to compile gcc -O2 main.c -o main
//to run ./main <input.txt >output.txt
#include <ctype.h>
#include <search.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

    /* INPUT SPLITTING - Sania Rashid
    int chunk = 0;
    char word[101];
    while (scanf("%100s", word) == 1) {
        for (char *p = word; *p; p++) *p = tolower(*p);
        write(masterToMappers[chunk % N][1], word, strlen(word) + 1);
        chunk++;
    }
    for (int i = 0; i < N; i++) close(masterToMappers[i][1]);
    */

    count* words = calloc(MAX_UNIQUES, sizeof(count));
    int num_words = 0;

    // Allocate hash table.
    if (hcreate(MAX_UNIQUES) == 0) {
        fprintf(stderr, "error creating hash table\n");
        return 1;
    }

    char word[101]; // 100-char word plus NUL byte
    while (scanf("%100s", word) != EOF) {
        // Convert word to lower case in place.
        for (char* p = word; *p; p++) {
            *p = tolower(*p);
        }

        // Search for word in hash table.
        ENTRY item = {word, NULL};
        ENTRY* found = hsearch(item, FIND);
        if (found != NULL) {
            // Word already in table, increment count.
            int* nptr = (int*)found->data;
            (*nptr)++;
        } else {
            // Word not in table, insert it with count 1.
            item.key = strdup(word); // need to copy word
            if (item.key == NULL) {
                fprintf(stderr, "out of memory in strdup\n");
                return 1;
            }
            int* nptr = malloc(sizeof(int));
            if (nptr == NULL) {
                fprintf(stderr, "out of memory in malloc\n");
                return 1;
            }
            *nptr = 1;
            item.data = nptr;
            ENTRY* entered = hsearch(item, ENTER);
            if (entered == NULL) {
                fprintf(stderr, "table full, increase MAX_UNIQUES\n");
                return 1;
            }

            // And add to words list for iterating.
            words[num_words].word = item.key;
            num_words++;
        }
    }

    // Iterate once to add counts to words list, then sort.
    for (int i = 0; i < num_words; i++) {
        ENTRY item = {words[i].word, NULL};
        ENTRY* found = hsearch(item, FIND);
        if (found == NULL) { // shouldn't happen
            fprintf(stderr, "key not found: %s\n", item.key);
            return 1;
        }
        words[i].count = *(int*)found->data;
    }
    qsort(&words[0], num_words, sizeof(count), cmp_count); 

    // Iterate again to print output.
    for (int i = 0; i < num_words; i++) {
        printf("%s %d\n", words[i].word, words[i].count);
    }

    return 0;
}
