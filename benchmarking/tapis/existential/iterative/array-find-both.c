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
  bool found = false;
  unsigned int i = 0;
  int j = N;
  while(i < N && j > 0 && i <= j) {
    if(array[i] == v) {
      found = true;
    }
    if(array[j - 1] == v) {
      found = true;
    }
    i++;
    j--;
  }
  //*-- specification
  assert_exp("(=> found (exists ((k Int)) (and (<= 0 k) (< k N) (= ([] array k) v))))");

  return 0;
}
