.section .rodata.map_png, "a", %progbits
.balign 4
.global map_png
.type map_png, %object
map_png:
    .incbin "bottom-map.png"
.Lmap_end:
.size map_png, .Lmap_end - map_png

.balign 4
.global map_png_size
.type map_png_size, %object
map_png_size:
    .word .Lmap_end - map_png
.size map_png_size, 4

.balign 4
.global map_detail_png
.type map_detail_png, %object
map_detail_png:
    .incbin "pic/map.png"
.Ldetail_end:
.size map_detail_png, .Ldetail_end - map_detail_png

.balign 4
.global map_detail_png_size
.type map_detail_png_size, %object
map_detail_png_size:
    .word .Ldetail_end - map_detail_png
.size map_detail_png_size, 4
