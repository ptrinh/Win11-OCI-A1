/* A program for MS-DOS (MZ), to see whether a Windows starts such programs. Shows its arguments and waits for a key. */
#include <stdio.h>
#include <stdlib.h>
#include <conio.h>
#include <dos.h>

int main(int argc, char **argv)
{
    int i;
    printf("Hello from an MS-DOS program\r\nDOS %d.%d says the system;", _osmajor, _osminor);
    for (i = 1; i < argc; i++) printf(" [%s]", argv[i]);
    printf("\r\nPress a key to end.\r\n");
    if (argc > 1 && argv[1][0] == '-') return 7;   /* -anything: do not wait */
    getch();
    return 0;
}
