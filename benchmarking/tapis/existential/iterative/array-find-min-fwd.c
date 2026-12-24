//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

int main() {

  //*-- precondition
  unsigned int N;
  assume(N > 0);
  int array[N];
  int v;
  //*-- computation
  int min = array[0];
  int j = N;
  while(j > 0) {
    if(array[j - 1] <= min) {
      min = array[j - 1];
    }
    j--;
  }
  //*-- specification
  assert_exp("(exists ((k Int)) (and (<= 0 k) (< k N) (= ([] array k) min)))");

  return 0;
}
