#include <stdio.h>
#include <stdlib.h>


int *concat(int *array1,int *array2){
  int *final = malloc(10);

  for(int i=0;i<5;i++){
    final[i] = array1[i];
  }

  for(int i=0;i<5;i++){
    final[5+i] = array2[i];
  }

  return &final[0];
}

int main(void){
  printf("hello from concat\n");
  
  int arr1[] = {1,2,3,4,5};
  int arr2[] = {6,7,8,9,11};

  int *result = concat(arr1,&arr2[0]);

  for(int i=0;i<10;i++){
    printf("%d \n",result[i]);
  }

  return 1;
}
