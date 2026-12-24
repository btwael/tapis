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
  unsigned int i = 1;
  while(i < N) {
    if(array[i] > max) {
      max = array[i];
    }
    i++;
  }
  //*-- specification
  assert_exp("(forall ((k Int)) (=> (and (<= 0 k) (< k N)) (<= ([] array k) max)))");
  assert_exp("(exists ((j Int)) (and (<= 0 j) (< j N) (= ([] array j) max)))");

  return 0;
}
