//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

int main() {

  //*-- precondition
  unsigned int N;
  assume(N > 1);
  int array[N];
  //*-- computation
  unsigned int i = N;
  while(i > 1) {
    array[i - 2] = array[i - 1];
    i = i - 2;
  }
  //*-- specification
  assert_exp("(forall ((k Int)) (=> (and (<= i k) (< k N)) "
             "(exists ((j Int)) (and (<= i j) (< j N) (not (= k j)) (= ([] array k) ([] array j))))))");

  return 0;
}
