#include <stdio.h>

int main(void){
  FILE *fp;

  char buffer[1024];

  fp = fopen("text.txt","r");
  
  //fgetc, fgets,fscanf  
  while((fgets(buffer,sizeof buffer, fp)) != NULL) {
    printf("%s \n",buffer);
  }

  fclose(fp);
}
