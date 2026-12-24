//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

int main() {

  //*-- precondition
  unsigned int N;
  assume(N > 0);
  int array1[N];
  int array2[N];
  int v;
  //*-- computation
  bool equals = true;
  unsigned int i = 0;
  while(i < N) {
    if(array1[i] != array2[i]) {
      equals = false;
    }
    i++;
  }
  //*-- specification
  assert_exp("(=> (not equals) (exists ((k Int)) (and (<= 0 k) (< k N) (not (= ([] array1 k) ([] array2 k))))))");

  return 0;
}
