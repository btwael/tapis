//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

int main() {

  //*-- precondition
  unsigned int N;
  assume(N > 1);
  int array[N];
  //*-- computation
  unsigned int i = 0;
  while(i < N - 1) {
    array[i + 1] = array[i];
    i = i + 2;
  }
  //*-- specification
  assert_exp("(forall ((k Int)) (=> (and (<= 0 k) (< k i)) "
             "(exists ((j Int)) (and (<= 0 j) (< j i) (not (= k j)) (= ([] array k) ([] array j))))))");

  return 0;
}
