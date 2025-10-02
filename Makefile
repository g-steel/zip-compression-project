wzip: wzip.o
	gcc -o wzip wzip.o -pthread

wzip.o: wzip.c
	gcc -c wzip.c -pthread
