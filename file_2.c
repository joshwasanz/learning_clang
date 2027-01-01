#include <stdio.h>

int main(void){
  
  FILE *fp;
  char buffer[1024];
  int age;
  float weight;

  fp = fopen("data.txt", "r");

  while((fscanf(fp,"%s" "%d" "%f",buffer,&age,&weight) == 3)){
    printf("name is %s and is %d years old and weighs %f kilograms\n",buffer,age,weight);
  }

  return 0;
}

// asm, 01010 --> (arm,risc,x86) 
