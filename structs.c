#include <stdio.h>


// create a struct -> strings, arrays, integers, array of strings  
// add functions in a struct (like impl struct in rust functions for the fields in the struct)
// mutate values in the struct 

struct Office{
  char *name;
  int count;
  int elements[5]; // 1,2,3,4,5 --> use helper functions and get sum;
  char *employees[2];

};

int doubler(int *count){
  int result;

  result = *count * 2;

  return result;
}

void change_name(struct Office *off){
  off->name = "Google";
}

void update_employees(struct Office *off){
  char *emp[] = {"Elon","Zuck"};

  for(int i=0;i<2;i++){
    off->employees[i] = emp[i];
  }

  off->employees[2] = "Peter";
}

int main(void){
  printf("hello form struts\n");

  struct Office ops1 = {"Apple", 2, {1,2,3,4,5},{"Greta","Max"}};

  printf("office name is %s\n",ops1.name);
  printf("count is %d \n",ops1.count);
  

  for(int i=0;i<5;i++){
    printf("elements %d \n",ops1.elements[i]);
  }

  for(int i=0;i<2;i++){
    printf("employees are %s \n",ops1.employees[i]);
  }

  int new_count = doubler(&ops1.count);
  printf("new count is %d\n",new_count);

  change_name(&ops1);

  printf("office name is %s\n",ops1.name);

  update_employees(&ops1);
  
  for(int i=0;i<3;i++){
    printf("employees are %s \n",ops1.employees[i]);
  }

  return 0;
}
