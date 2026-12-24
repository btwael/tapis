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
  int max = array[0];
  int j = N;
  while(j > 0) {
    if(array[j - 1] >= max) {
      max = array[j - 1];
    }
    j--;
  }
  //*-- specification
  assert_exp("(exists ((k Int)) (and (<= 0 k) (< k N) (= ([] array k) max)))");

  return 0;
}
