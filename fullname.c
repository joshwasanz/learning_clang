#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>



char *fullname(char *firstname, char *lastname){
  
  size_t len = strlen(firstname) + strlen(lastname);

  char *final = malloc(len+1);

  for(size_t i=0; i< strlen(firstname);i++){
    final[i] = firstname[i];
  }

  for(size_t i=0;i< strlen(lastname);i++){
    final[strlen(firstname) + i] = lastname[i];
  }
  
  final[7] = '\0';

  return final;
}

int main(void){
  printf("everything's working from fullname\n");

  char *fname = "Max";
  char *lname = "Lane";

  char *result = fullname(fname, &lname[0]);

  printf("%s\n",result);

  return 0;
}
