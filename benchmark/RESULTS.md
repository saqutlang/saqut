# Sonuçlar

Bu dosyayı `run.py` üretir, elle değiştirmeyin. Ölçülerin tanımı [README.md](README.md) içindedir.

## Hız, C++'a göre yüzde

C++ = %100. Büyük değer daha hızlıdır: %50 yarı hız, %200 iki kat hız demektir.

| Dil | fib | collatz | nqueens | mandelbrot | nbody | matmul | sieve | mergesort | hashmap | binarytrees |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| C++ | %100 | %100 | %100 | %100 | %100 | %100 | %100 | %100 | %100 | %100 |
| Rust | %105 | %107 | %98 | %100 | %137 | %99 | %84 | %93 | %104 | %79 |
| Go | %71 | %51 | %100 | %92 | %70 | %22 | %81 | %86 | %102 | %178 |
| Java | %85 | %47 | %97 | %97 | %67 | %84 | %68 | %87 | %92 | %636 |
| saQut v2 | %102 | %105 | %78 | %94 | %56 | %17 | %73 | %74 | %90 | %157 |
| saQut v1 (JIT) | %11 | %8,7 | %35 | %90 | %4,6 | %1,4 | %7,6 | %14 | %11 | %15 |
| saQut v1 (VM) | %1,5 | %1,0 | %3,9 | %2,2 | %1,1 | %0,2 | %1,6 | %2,2 | %4,4 | %9,0 |

![Genel sıralama](results/overall.svg)

![Algoritma başına C++'a oran](results/ratio.svg)

## v2, v1'den kaç kat hızlı

| Algoritma | v1 JIT'e göre | v1 VM'e göre |
|---|---:|---:|
| `fib` | 9.31x | 67.5x |
| `collatz` | 12.1x | 109x |
| `nqueens` | 2.20x | 20.2x |
| `mandelbrot` | 1.04x | 43.7x |
| `nbody` | 12.2x | 51.4x |
| `matmul` | 11.7x | 93.6x |
| `sieve` | 9.60x | 44.6x |
| `mergesort` | 5.17x | 33.8x |
| `hashmap` | 8.16x | 20.6x |
| `binarytrees` | 10.7x | 17.5x |
| **geometrik ortalama** | **6.61x** | **42.0x** |

![v1 ve v2](results/v1-v2.svg)

## Kararlı süre (tur başına ms)

| Algoritma | C++ | Rust | Go | Java | saQut v2 | saQut v1 (JIT) | saQut v1 (VM) |
|---|---:|---:|---:|---:|---:|---:|---:|
| `fib` | 30.2 | 28.8 | 42.6 | 35.5 | 29.7 | 276 | 2003 |
| `collatz` | 38.0 | 35.6 | 74.7 | 81.2 | 36.2 | 437 | 3937 |
| `nqueens` | 31.1 | 31.7 | 31.3 | 32.0 | 40.0 | 88.0 | 808 |
| `mandelbrot` | 58.7 | 58.9 | 64.0 | 60.8 | 62.3 | 65.0 | 2723 |
| `nbody` | 28.0 | 20.5 | 40.2 | 42.0 | 49.6 | 603 | 2549 |
| `matmul` | 11.1 | 11.3 | 50.8 | 13.3 | 67.3 | 786 | 6301 |
| `sieve` | 30.9 | 36.7 | 38.1 | 45.3 | 42.3 | 406 | 1886 |
| `mergesort` | 87.7 | 94.7 | 102 | 100 | 119 | 614 | 4014 |
| `hashmap` | 73.9 | 71.4 | 72.4 | 80.4 | 82.4 | 673 | 1698 |
| `binarytrees` | 87.6 | 110 | 49.3 | 13.8 | 55.9 | 597 | 978 |

## İlk tur (ms)

| Algoritma | C++ | Rust | Go | Java | saQut v2 | saQut v1 (JIT) | saQut v1 (VM) |
|---|---:|---:|---:|---:|---:|---:|---:|
| `fib` | 43.3 | 46.5 | 78.3 | 42.7 | 29.8 | 283 | 1951 |
| `collatz` | 30.1 | 29.8 | 66.8 | 73.1 | 30.3 | 400 | 3228 |
| `nqueens` | 34.3 | 35.4 | 33.6 | 34.5 | 40.2 | 89.0 | 811 |
| `mandelbrot` | 88.5 | 92.2 | 65.7 | 64.5 | 62.4 | 95.0 | 2763 |
| `nbody` | 64.5 | 23.9 | 59.3 | 54.6 | 49.7 | 589 | 2561 |
| `matmul` | 20.2 | 40.4 | 54.7 | 44.4 | 68.7 | 792 | 6303 |
| `sieve` | 36.1 | 61.9 | 44.7 | 56.4 | 43.4 | 395 | 1886 |
| `mergesort` | 99.3 | 117 | 122 | 117 | 119 | 604 | 3985 |
| `hashmap` | 77.8 | 82.3 | 79.9 | 95.6 | 90.6 | 681 | 1639 |
| `binarytrees` | 125 | 108 | 61.1 | 27.1 | 57.8 | 650 | 1014 |

## Başlangıç (ms)

Derleme ya da JVM açılışı ile süre dışında tutulan veri hazırlığı.

| Algoritma | C++ | Rust | Go | Java | saQut v2 | saQut v1 (JIT) | saQut v1 (VM) |
|---|---:|---:|---:|---:|---:|---:|---:|
| `fib` | 4.18 | 2.55 | 4.61 | 51.7 | 77.1 | 4.84 | 0.90 |
| `collatz` | 2.56 | 2.35 | 3.70 | 29.5 | 100 | 12.5 | 5.60 |
| `nqueens` | 5.16 | 3.00 | 4.03 | 31.6 | 62.3 | 5.10 | 2.78 |
| `mandelbrot` | 5.11 | 2.79 | 3.07 | 30.2 | 89.7 | 12.2 | 5.72 |
| `nbody` | 4.98 | 2.63 | 3.12 | 40.7 | 128 | 15.1 | 7.10 |
| `matmul` | 7.75 | 7.51 | 6.33 | 63.4 | 97.4 | 20.4 | 67.8 |
| `sieve` | 4.70 | 3.94 | 4.86 | 44.9 | 70.4 | 16.7 | 15.7 |
| `mergesort` | 42.4 | 46.1 | 41.8 | 69.0 | 106 | 245 | 686 |
| `hashmap` | 76.5 | 85.2 | 68.9 | 122 | 178 | 527 | 1552 |
| `binarytrees` | 5.78 | 3.21 | 3.77 | 35.8 | 103 | 30.4 | 18.4 |

## Toplam süre, 7 tur (ms)

| Algoritma | C++ | Rust | Go | Java | saQut v2 | saQut v1 (JIT) | saQut v1 (VM) |
|---|---:|---:|---:|---:|---:|---:|---:|
| `fib` | 229 | 222 | 340 | 323 | 286 | 2002 | 13952 |
| `collatz` | 259 | 244 | 518 | 585 | 344 | 2987 | 26677 |
| `nqueens` | 231 | 236 | 225 | 259 | 343 | 625 | 5665 |
| `mandelbrot` | 447 | 447 | 456 | 460 | 527 | 498 | 19115 |
| `nbody` | 238 | 150 | 304 | 347 | 481 | 4219 | 17948 |
| `matmul` | 99.0 | 121 | 365 | 234 | 572 | 5529 | 44082 |
| `sieve` | 227 | 282 | 284 | 373 | 386 | 2877 | 13189 |
| `mergesort` | 673 | 733 | 785 | 787 | 938 | 4507 | 28707 |
| `hashmap` | 605 | 597 | 602 | 701 | 768 | 5250 | 13279 |
| `binarytrees` | 658 | 770 | 362 | 163 | 503 | 4304 | 6922 |

## CPU süresi, bütün çekirdekler (ms)

| Algoritma | C++ | Rust | Go | Java | saQut v2 | saQut v1 (JIT) | saQut v1 (VM) |
|---|---:|---:|---:|---:|---:|---:|---:|
| `fib` | 226 | 219 | 338 | 346 | 282 | 1985 | 13900 |
| `collatz` | 254 | 242 | 517 | 597 | 342 | 2969 | 26523 |
| `nqueens` | 229 | 233 | 224 | 274 | 341 | 620 | 5651 |
| `mandelbrot` | 443 | 445 | 454 | 476 | 523 | 493 | 18980 |
| `nbody` | 236 | 149 | 302 | 409 | 477 | 4198 | 17880 |
| `matmul` | 98.2 | 119 | 368 | 300 | 569 | 5501 | 43925 |
| `sieve` | 222 | 278 | 286 | 425 | 383 | 2861 | 13144 |
| `mergesort` | 667 | 726 | 785 | 837 | 932 | 4492 | 28606 |
| `hashmap` | 598 | 582 | 604 | 746 | 761 | 5219 | 13228 |
| `binarytrees` | 654 | 760 | 780 | 198 | 500 | 4270 | 6887 |

## En yüksek bellek (MB)

| Algoritma | C++ | Rust | Go | Java | saQut v2 | saQut v1 (JIT) | saQut v1 (VM) |
|---|---:|---:|---:|---:|---:|---:|---:|
| `fib` | 4.13 | 2.36 | 5.61 | 45.6 | 72.5 | 6.01 | 4.61 |
| `collatz` | 4.10 | 2.36 | 3.62 | 46.0 | 72.9 | 6.01 | 4.64 |
| `nqueens` | 4.13 | 2.36 | 3.65 | 46.0 | 72.8 | 6.02 | 4.64 |
| `mandelbrot` | 4.12 | 2.36 | 5.62 | 44.2 | 74.8 | 6.04 | 4.72 |
| `nbody` | 4.13 | 2.36 | 5.62 | 46.8 | 74.7 | 7.95 | 4.98 |
| `matmul` | 7.80 | 6.02 | 14.2 | 68.6 | 79.0 | 18.7 | 17.2 |
| `sieve` | 13.6 | 11.9 | 25.4 | 118 | 82.1 | 301 | 305 |
| `mergesort` | 11.8 | 9.99 | 20.5 | 105 | 80.8 | 61.9 | 61.0 |
| `hashmap` | 43.8 | 42.0 | 52.4 | 329 | 113 | 296 | 298 |
| `binarytrees` | 8.12 | 6.36 | 10.5 | 154 | 77.5 | 53.6 | 52.4 |

![Bellek](results/memory.svg)

## Ölçümün güvenilirliği

Program başına süreç sayısı: 3 (v1 VM: 1). Ölçüm sırasında başka programların kullanmasına izin verilen CPU: en çok 0.5 çekirdek.

- Bu sınırı aşan ölçümler: `fib`/saQut v1 (VM)
- Süreçler arasında %10'dan fazla oynayanlar: `sieve`/C++, `sieve`/Rust, `sieve`/Java, `hashmap`/C++, `hashmap`/Go, `hashmap`/saQut v2

## Ortam

- **date:** 2026-12-23 19:34
- **cpu:** Intel(R) Core(TM) i5-10200H CPU @ 2.40GHz
- **threads:** 8
- **kernel:** 7.3.9-1-MANJARO
- **memory_gb:** 15
- **C++:** clang version 23.1.7
- **Rust:** rustc 1.98.1 (48a229cea 2026-09-01)
- **Go:** go version go1.27.5-X:nodwarf5 linux/amd64
- **Java:** openjdk version "27.0.1.1" 2026-11-17
- **saQut v1:** saQut 1.0.0
- **saQut v2:** saqut 2.0.0-alpha (SHA-256 28ea086f345de05d)
