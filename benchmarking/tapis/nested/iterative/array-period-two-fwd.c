//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

int main() {

  //*-- precondition
  unsigned int N;
  assume(N > 3);
  int array[N];
  //*-- computation
  unsigned int i = 2;
  while(i < N) {
    array[i] = array[i - 2];
    i++;
  }
  //*-- specification
  assert_exp("(forall ((k Int)) (=> (and (<= 0 k) (< k N)) "
             "(exists ((j Int)) (and (<= 0 j) (< j N) (not (= k j)) (= ([] array k) ([] array j))))))");

  return 0;
}
