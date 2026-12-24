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
  while(i < N) {
    if(min >= array[i]) {
      min = array[i];
    }
    i++;
  }
  //*-- specification
  assert_exp("(exists ((k Int)) (and (<= 0 k) (< k N) (= ([] array k) min)))");

  return 0;
}
