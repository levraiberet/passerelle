// Mise au propre des chemins : prefixes \\\\?\\, partages, points de fin.
#include <windows.h>
#include <stdio.h>
int main(void){const char*t[]={"\\\\?\\?\\z","\\\\?\\?\\a\\..\\b","\\\\?\\?\\..\\b","\\\\?\\?\\a\\.\\b.","\\\\?\\?\\","\\\\?\\?\\a/b","\\\\?\\?","\\\\?\\C:\\a\\..\\..\\b","\\\\srv\\part\\..\\x","\\\\.\\C:\\a\\..\\b","\\\\?\\?\\a\\..\\..\\..\\b","\\\\srv\\part\\a\\..\\..\\..\\b","C:\\a. \\b ","\\\\?\\C:\\a. \\b ","C:\\a\\...\\b", "C:\\nul","\\\\?\\C:","\\\\srv\\part"};
for(int i=0;i<sizeof t/sizeof*t;i++){char b[300]="";DWORD r=GetFullPathNameA(t[i],300,b,0);printf("%s -> %lu %s|\n",t[i],r,b);}}
