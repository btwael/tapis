//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

int main() {

  //*-- precondition
  unsigned int N;
  assume(N > 0);
  int array[N];
  //*-- computation
  int max = array[0];
  unsigned int i = 0;
  int j = N;
  while(i < N && j > 0 && i <= j) {
    if(array[i] > max) {
      max = array[i];
    }
    if(array[j - 1] > max) {
      max = array[j - 1];
    }
    i++;
    j--;
  }
  //*-- specification
  assert_exp("(exists ((k Int)) (and (<= 0 k) (< k N) (= ([] array k) max)))");

  return 0;
}
