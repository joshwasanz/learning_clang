#include <stddef.h>
#include <stdio.h>
#include <string.h>


char *fullname(char *firstname, char *lastname){
  char *final = firstname;
  printf("final is %s\n ",final); 
  size_t firstname_len = strlen(firstname);
  size_t lastname_len = strlen(lastname);
  size_t maximum = firstname_len + lastname_len;

  for(size_t i = firstname_len;i<maximum;i++){
    printf("inside the loop %d\n",final[firstname_len]);
    printf("lname insde the loop %c\n",lastname[(firstname_len)-3]);
    final[firstname_len] = lastname[(firstname_len)-3];
  }

  printf("fname %zu lname %zu \n",firstname_len,lastname_len);


  return final;
}

int main(void) {
  printf("everything working fine in file 3\n");
    
  char *fname = "Max";
  char *lname = "Lane";

  char *result = fullname(&fname[0], lname);

  printf("%d",fname[3]);
  
  printf("hello world\n");


  printf("%s\n",result);

  return 0;
}
