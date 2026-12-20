-- type: reply
-- name: Встреча
-- description: Время в часовом поясе собеседника
-- choices: +5 мин|+15 мин|+30 мин|+1 ч
local minutes = ({5, 15, 30, 60})[choice]
local target = unix + minutes * 60
return "Встречаемся <t:" .. target .. ":t> (<t:" .. target .. ":R>)"
