#include <stdio.h>


int main(void){
  FILE *fp;
  
  fp = fopen("ex.txt", "w");
  char *name = "Alice";
  int age = 4;
  float ratio = 2.5;
  
  int count = 0;

  while(count != 5){
    fputc('W', fp);
    fputc('\n',fp);
    ++count;
  }

  for(int i=0;i<5;i++){
    fputs("Hello from Mars \n",fp);
  }

  // Alice 20 2.5

  fprintf(fp,"%s" "%d" "%f \n",name,age,ratio );

  fclose(fp);

  return 0;
}
