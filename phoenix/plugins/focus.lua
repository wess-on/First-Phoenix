-- name: Фокус
-- description: Цикл работы 25 минут и отдыха 5 минут
local phase = elapsed % 1800
local work = phase < 1500
local left = (work and 1500 or 1800) - phase
local seconds = left % 60
return (work and "Фокус " or "Отдых ") .. (left // 60) .. ":" .. (seconds < 10 and "0" or "") .. seconds
