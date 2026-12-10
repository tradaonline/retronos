CHECKS += check-tg5050-datapart
#| where the TG5050's first start puts its exFAT storage partition (`tg5050-datapart`), over a
#| made-up `/sys`: p6 after p5 on a 4 MiB boundary, made on a legacy 5 GiB p1 card only when it
#| holds all of p1, and p1's data moved with a marker so a failed or cut-short move never hides it
