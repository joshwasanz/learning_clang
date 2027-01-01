
#include <stdio.h>

int array_sum(int *arr,size_t len){
  int sum = 0;
  for(size_t i=0;i<len;i++){
    sum += arr[i];
  }
  return sum;
}


int main(){
  printf("everything is working\n");

  int numbers[5];


  // getting values from the user
  printf("enter 5 numbers for getting the sum\n");
  for(int i=0;i<5;i++) {
    scanf("%d",&numbers[i]);
  }

  int result = array_sum(&numbers[0],5);

  printf(" sum is %d\n",result);


  return 0;
} 
