#include <stdio.h>



struct Animal {
  int age;
  char *name;
};


int main(void) {
  printf("hello world\n");

  struct Animal dog;

  dog.age = 2;
  dog.name = "Max";

  char *name = "Welsh";

  printf("%s\n",name);


  // int arr
  
    int numbers[5] = {1,2,3,4,5};

    for(int i=0;i<5;i++) {
      printf("%d\n",numbers[i]);
    }

  // float
    float floaties[5] = {0.1,0.4,0.6,0.8,1};

    for(int i=0;i<5;i++){
      printf("%f\n",floaties[i]);
    }

  // string array -> ["hi","hello"];
  // string --> char *name   *greetings[]
    char *greetings[2] = {"hi","hello"};
    
    printf("%s\n",greetings[0]);


  return 0;
}
