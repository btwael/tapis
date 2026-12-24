//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

int main() {

  //*-- precondition
  unsigned int N;
  assume(N > 0);
  int array[N];
  //*-- computation
  int min = array[0];
  unsigned int i = 0;
  int j = N;
  while(i < N && j > 0 && i <= j) {
    if(array[i] < min) {
      min = array[i];
    }
    if(array[j - 1] < min) {
      min = array[j - 1];
    }
    i++;
    j--;
  }
  //*-- specification
  assert_exp("(exists ((k Int)) (and (<= 0 k) (< k N) (= ([] array k) min)))");

  return 0;
}
